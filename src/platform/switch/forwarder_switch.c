#include "platform/platform.h"

#include <string.h>

#include <switch.h>

#include "features/forwarder/forwarder_builder.h"
#include "features/forwarder/nca.h"
#include "NintendoLogo_png.h"
#include "StartupMovie_gif.h"
#include "loader_npdm.h"
#include "loader_nso.h"
#include "shared/logger.h"

/*
 * Sources from which the console derives the key of the NCA headers. They are the same on every console
 * and are not keys themselves: only the security processor of the console turns them into the key.
 * Every forwarder installer relies on them.
 */
static const uint8_t HEADER_KEK_SOURCE[0x10] = {
    0x1F, 0x12, 0x91, 0x3A, 0x4A, 0xCB, 0xF0, 0x0D, 0x4C, 0xDE, 0x3A, 0xF6, 0xD5, 0x23, 0x88, 0x2A,
};
static const uint8_t HEADER_KEY_SOURCE[0x20] = {
    0x5A, 0x3E, 0xD8, 0x4F, 0xDE, 0xC0, 0xD8, 0x26, 0x31, 0xF7, 0xE2, 0x5D, 0x19, 0x7B, 0xF5, 0xD0,
    0x1C, 0x9B, 0x7B, 0xFA, 0xF6, 0x28, 0x18, 0x3D, 0x71, 0xF6, 0x4D, 0x73, 0xF1, 0x50, 0xB9, 0xD2,
};

#define HEADER_KEY_SIZE 0x20

/** Forwarders are installed on the microSD, never in the memory of the console. */
#define FORWARDER_STORAGE NcmStorageId_SdCard

// Commands of the application manager of ns that libnx does not wrap
#define NS_COMMAND_PUSH_APPLICATION_RECORD 16
#define NS_COMMAND_INVALIDATE_APPLICATION_CONTROL_CACHE 404

/** Event recorded with the application: it has just been installed. */
#define APPLICATION_RECORD_INSTALLED 3

/** Result of ns when the application to delete does not exist. */
#define NS_RESULT_APPLICATION_NOT_FOUND 0x410

/**
 * @brief Content storage of an application, as ns records it.
 */
typedef struct {
    NcmContentMetaKey key;
    uint8_t storage_id;
    uint8_t padding[7];
} ContentStorageRecord;

/**
 * @brief Content metadata of an application, as the content meta database stores it.
 */
typedef struct {
    NcmContentMetaHeader header;
    NcmApplicationMetaExtendedHeader extended_header;
    NcmContentInfo infos[FORWARDER_NCA_COUNT];
} ApplicationContentMeta;

/**
 * @brief Derives the key of the NCA headers with the security processor of the console.
 * @param key Buffer of HEADER_KEY_SIZE bytes receiving the key.
 * @return true on success.
 */
static bool derive_header_key(uint8_t *key) {
    Result result = splCryptoInitialize();
    if (R_FAILED(result)) {
        LOG_ERROR("Forwarder: spl unavailable (0x%X)", result);
        return false;
    }

    uint8_t sealed_kek[0x10];
    result = splCryptoGenerateAesKek(HEADER_KEK_SOURCE, 0, 0, sealed_kek);
    if (R_SUCCEEDED(result)) result = splCryptoGenerateAesKey(sealed_kek, HEADER_KEY_SOURCE, key);
    if (R_SUCCEEDED(result)) result = splCryptoGenerateAesKey(sealed_kek, HEADER_KEY_SOURCE + 0x10, key + 0x10);
    splCryptoExit();

    if (R_FAILED(result)) LOG_ERROR("Forwarder: header key derivation failed (0x%X)", result);
    return R_SUCCEEDED(result);
}

/**
 * @brief Encrypts the header of an NCA with AES-XTS, sector by sector, as the console expects.
 * @param header The NCA_HEADER_SIZE first bytes of the NCA.
 * @param context The header key.
 */
static void encrypt_header(uint8_t *header, void *context) {
    const uint8_t *key = context;
    Aes128XtsContext xts;
    aes128XtsContextCreate(&xts, key, key + 0x10, true);
    for (int sector = 0; sector < NCA_HEADER_SIZE / NCA_HEADER_SECTOR_SIZE; sector++) {
        uint8_t *data = header + sector * NCA_HEADER_SECTOR_SIZE;
        aes128XtsContextResetSector(&xts, sector, true);
        aes128XtsEncrypt(&xts, data, data, NCA_HEADER_SECTOR_SIZE);
    }
}

/**
 * @brief Writes one NCA to the microSD and registers it, replacing a previous copy.
 * @param storage Content storage of the microSD.
 * @param content Description of the NCA.
 * @param nca Bytes of the NCA.
 * @return true on success.
 */
static bool install_nca(NcmContentStorage *storage, const TitleContent *content, const ByteBuffer *nca) {
    NcmContentId content_id;
    memcpy(content_id.c, content->content_id, sizeof(content_id.c));

    NcmPlaceHolderId placeholder;
    Result result = ncmContentStorageGeneratePlaceHolderId(storage, &placeholder);
    if (R_SUCCEEDED(result)) result = ncmContentStorageCreatePlaceHolder(storage, &content_id, &placeholder, (s64)nca->size);
    if (R_SUCCEEDED(result)) result = ncmContentStorageWritePlaceHolder(storage, &placeholder, 0, nca->data, nca->size);
    if (R_FAILED(result)) {
        LOG_ERROR("Forwarder: cannot write content type %d (0x%X)", content->type, result);
        ncmContentStorageDeletePlaceHolder(storage, &placeholder);
        return false;
    }

    // The same content may already be there from an earlier install
    bool is_present = false;
    if (R_SUCCEEDED(ncmContentStorageHas(storage, &is_present, &content_id)) && is_present) {
        ncmContentStorageDelete(storage, &content_id);
    }

    result = ncmContentStorageRegister(storage, &content_id, &placeholder);
    if (R_FAILED(result)) {
        LOG_ERROR("Forwarder: cannot register content type %d (0x%X)", content->type, result);
        ncmContentStorageDeletePlaceHolder(storage, &placeholder);
        return false;
    }

    return true;
}

/**
 * @brief Writes and registers the three NCAs of a forwarder.
 * @param forwarder Built forwarder.
 * @return true on success.
 */
static bool install_contents(const Forwarder *forwarder) {
    NcmContentStorage storage;
    Result result = ncmOpenContentStorage(&storage, FORWARDER_STORAGE);
    if (R_FAILED(result)) {
        LOG_ERROR("Forwarder: cannot open the microSD content storage (0x%X)", result);
        return false;
    }

    bool is_installed = true;
    for (int index = 0; index < FORWARDER_NCA_COUNT && is_installed; index++) {
        is_installed = install_nca(&storage, &forwarder->contents[index], &forwarder->ncas[index]);
    }

    ncmContentStorageClose(&storage);
    return is_installed;
}

/**
 * @brief Fills the description of an NCA for the content meta database.
 * @param info Description to fill.
 * @param content NCA to describe.
 */
static void fill_content_info(NcmContentInfo *info, const TitleContent *content) {
    memset(info, 0, sizeof(*info));
    memcpy(info->content_id.c, content->content_id, sizeof(info->content_id.c));
    ncmU64ToContentInfoSize(content->size, info);
    info->content_type = (u8)content->type;
}

/**
 * @brief Gets the key that identifies the forwarder in the content meta database and in ns.
 * @param title_id Title of the forwarder.
 * @return The key.
 */
static NcmContentMetaKey make_meta_key(uint64_t title_id) {
    NcmContentMetaKey key = { 0 };
    key.id = title_id;
    key.type = NcmContentMetaType_Application;
    key.install_type = NcmContentInstallType_Full;
    return key;
}

/**
 * @brief Records the forwarder in the content meta database of the microSD: its metadata NCA first, then the others.
 * @param forwarder Built forwarder, its NCAs installed.
 * @return true on success.
 */
static bool register_meta(const Forwarder *forwarder) {
    ApplicationContentMeta meta = { 0 };
    meta.header.extended_header_size = sizeof(meta.extended_header);
    meta.header.content_count = FORWARDER_NCA_COUNT;
    meta.extended_header.patch_id = forwarder->title_id | 0x800;
    fill_content_info(&meta.infos[0], &forwarder->contents[FORWARDER_NCA_META]);
    fill_content_info(&meta.infos[1], &forwarder->contents[FORWARDER_NCA_PROGRAM]);
    fill_content_info(&meta.infos[2], &forwarder->contents[FORWARDER_NCA_CONTROL]);

    NcmContentMetaDatabase database;
    Result result = ncmOpenContentMetaDatabase(&database, FORWARDER_STORAGE);
    if (R_FAILED(result)) {
        LOG_ERROR("Forwarder: cannot open the content meta database (0x%X)", result);
        return false;
    }

    NcmContentMetaKey key = make_meta_key(forwarder->title_id);
    result = ncmContentMetaDatabaseSet(&database, &key, &meta, sizeof(meta));
    if (R_SUCCEEDED(result)) result = ncmContentMetaDatabaseCommit(&database);
    ncmContentMetaDatabaseClose(&database);

    if (R_FAILED(result)) LOG_ERROR("Forwarder: cannot record the content metadata (0x%X)", result);
    return R_SUCCEEDED(result);
}

/**
 * @brief Removes an earlier install of the same forwarder, so that it is replaced cleanly.
 * @param title_id Title of the forwarder.
 */
static void delete_previous_install(uint64_t title_id) {
    Result result = nsDeleteApplicationCompletely(title_id);
    if (R_SUCCEEDED(result)) LOG_INFO("Forwarder: replacing an earlier install of %016lX", title_id);
    else if (R_VALUE(result) != NS_RESULT_APPLICATION_NOT_FOUND) LOG_WARN("Forwarder: cannot delete the earlier install (0x%X)", result);
}

/**
 * @brief Adds the forwarder to the HOME menu and drops the cached icon of an earlier install.
 * @param title_id Title of the forwarder.
 * @return true on success.
 */
static bool push_application_record(uint64_t title_id) {
    Service manager;
    Result result = nsGetApplicationManagerInterface(&manager);
    if (R_FAILED(result)) {
        LOG_ERROR("Forwarder: cannot open the application manager (0x%X)", result);
        return false;
    }

    ContentStorageRecord record = { .key = make_meta_key(title_id), .storage_id = FORWARDER_STORAGE };
    const struct {
        uint8_t last_modified_event;
        uint8_t padding[7];
        uint64_t application_id;
    } input = { APPLICATION_RECORD_INSTALLED, { 0 }, title_id };

    result = serviceDispatchIn(&manager, NS_COMMAND_PUSH_APPLICATION_RECORD, input,
        .buffer_attrs = { SfBufferAttr_HipcMapAlias | SfBufferAttr_In },
        .buffers = { { &record, sizeof(record) } },
    );
    if (R_SUCCEEDED(result)) serviceDispatchIn(&manager, NS_COMMAND_INVALIDATE_APPLICATION_CONTROL_CACHE, title_id);
    serviceClose(&manager);

    if (R_FAILED(result)) LOG_ERROR("Forwarder: cannot add the title to the HOME menu (0x%X)", result);
    return R_SUCCEEDED(result);
}

bool platform_install_forwarder(const ForwarderRequest *request) {
    uint8_t header_key[HEADER_KEY_SIZE];
    if (!derive_header_key(header_key)) return false;

    const char *nro_path = request->nro_path;
    ForwarderInput input = {
        .nro_path = nro_path,
        .nacp = request->nacp,
        .icon = request->icon,
        .icon_size = request->icon_size,
        .name = request->name,
        .arguments = request->arguments,
        .is_user_selected_at_launch = request->is_user_selected_at_launch,
        .logo_png = NintendoLogo_png,
        .logo_png_size = NintendoLogo_png_size,
        .logo_gif = StartupMovie_gif,
        .logo_gif_size = StartupMovie_gif_size,
        .loader_nso = loader_nso,
        .loader_nso_size = loader_nso_size,
        .loader_npdm = loader_npdm,
        .loader_npdm_size = loader_npdm_size,
        .encrypt_header = encrypt_header,
        .encrypt_context = header_key,
    };
    Forwarder forwarder;
    bool is_installed = forwarder_build(&input, &forwarder);
    if (!is_installed) LOG_ERROR("Forwarder: cannot build the NCAs of %s", nro_path);
    else LOG_INFO("Forwarder: title %016lX built for %s", forwarder.title_id, nro_path);

    Result result = is_installed ? ncmInitialize() : 0;
    if (R_FAILED(result)) {
        LOG_ERROR("Forwarder: ncm unavailable (0x%X)", result);
        is_installed = false;
    }

    if (is_installed) {
        result = nsInitialize();
        if (R_SUCCEEDED(result)) {
            delete_previous_install(forwarder.title_id);
            is_installed = install_contents(&forwarder) && register_meta(&forwarder) && push_application_record(forwarder.title_id);
            nsExit();
        } else {
            LOG_ERROR("Forwarder: ns unavailable (0x%X)", result);
            is_installed = false;
        }
        ncmExit();
    }

    if (is_installed) LOG_INFO("Forwarder: %016lX installed", forwarder.title_id);
    forwarder_free(&forwarder);
    memset(header_key, 0, sizeof(header_key));
    return is_installed;
}
