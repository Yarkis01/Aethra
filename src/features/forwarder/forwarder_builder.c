#include "features/forwarder/forwarder_builder.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "features/forwarder/nca.h"
#include "features/forwarder/pfs0.h"
#include "features/forwarder/romfs.h"

/** Bits of the hash kept in the title id: the prefix byte and the low 12 bits stay free. */
#define TITLE_ID_HASH_MASK 0x00FFFFFFFFFFF000ull

/** Block size of the hash table of the executable section, as in official programs. */
#define EXEFS_HASH_BLOCK_SIZE 0x10000

/** Block size of the hash table of the logo section. */
#define LOGO_HASH_BLOCK_SIZE 0x1000

/** Longest arguments given to the homebrew, terminator included. */
#define ARGUMENTS_LENGTH 640

#define CNMT_NAME_LENGTH 64

/**
 * @brief Encrypts the header of a built NCA, then describes it for the content metadata.
 * @param input Input holding the encryptor.
 * @param nca NCA to finish.
 * @param content Description to fill.
 * @param type Kind of the NCA for the content metadata.
 */
/**
 * @brief Checks whether the forwarder has a startup logo: the picture and the animation, both.
 * @param input What the forwarder is made of.
 * @return true when both are given.
 */
static bool has_startup_logo(const ForwarderInput *input) {
    return input->logo_png != NULL && input->logo_png_size > 0 && input->logo_gif != NULL && input->logo_gif_size > 0;
}

static void finish_nca(const ForwarderInput *input, ByteBuffer *nca, TitleContent *content, ContentType type) {
    input->encrypt_header(nca->data, input->encrypt_context);
    content->type = type;
    title_content_describe(content, nca->data, nca->size);
}

/**
 * @brief Builds the program NCA: the loader, then a RomFS telling it which homebrew to open.
 * @param input What the forwarder is made of.
 * @param forwarder Forwarder being built.
 * @return true on success.
 */
static bool build_program(const ForwarderInput *input, Forwarder *forwarder) {
    uint8_t *npdm = malloc(input->loader_npdm_size);
    if (npdm == NULL) return false;

    memcpy(npdm, input->loader_npdm, input->loader_npdm_size);
    if (!npdm_set_program_id(npdm, input->loader_npdm_size, forwarder->title_id)) {
        free(npdm);
        return false;
    }

    // The loader reads the arguments as a command line whose first word is the path
    char arguments[ARGUMENTS_LENGTH];
    bool has_arguments = input->arguments != NULL && input->arguments[0] != '\0';
    snprintf(arguments, sizeof(arguments), "\"%s\"%s%s", input->nro_path, has_arguments ? " " : "", has_arguments ? input->arguments : "");

    const ArchiveFile exefs_files[] = {
        { "main", input->loader_nso, input->loader_nso_size },
        { "main.npdm", npdm, input->loader_npdm_size },
    };
    const ArchiveFile romfs_files[] = {
        { "nextArgv", (const uint8_t *)arguments, strlen(arguments) },
        { "nextNroPath", (const uint8_t *)input->nro_path, strlen(input->nro_path) },
    };

    // The console looks for these two names in the logo of a title, whatever the files were called before
    const ArchiveFile logo_files[] = {
        { "NintendoLogo.png", input->logo_png, input->logo_png_size },
        { "StartupMovie.gif", input->logo_gif, input->logo_gif_size },
    };

    ByteBuffer exefs;
    ByteBuffer romfs;
    ByteBuffer logo;
    byte_buffer_init(&exefs);
    byte_buffer_init(&romfs);
    byte_buffer_init(&logo);
    bool is_logo_shown = has_startup_logo(input);
    bool is_built = pfs0_build(exefs_files, 2, &exefs)
        && romfs_build(romfs_files, 2, &romfs)
        && (!is_logo_shown || pfs0_build(logo_files, 2, &logo));
    free(npdm);

    if (is_built) {
        // The logo, when there is one, is the third section of a program
        const NcaSection sections[] = {
            { NCA_SECTION_PFS0, exefs.data, exefs.size, EXEFS_HASH_BLOCK_SIZE },
            { NCA_SECTION_ROMFS, romfs.data, romfs.size, 0 },
            { NCA_SECTION_PFS0, logo.data, logo.size, LOGO_HASH_BLOCK_SIZE },
        };
        ByteBuffer *nca = &forwarder->ncas[FORWARDER_NCA_PROGRAM];
        is_built = nca_build(NCA_CONTENT_PROGRAM, forwarder->title_id, sections, is_logo_shown ? 3 : 2, nca);
        if (is_built) finish_nca(input, nca, &forwarder->contents[FORWARDER_NCA_PROGRAM], CONTENT_TYPE_PROGRAM);
    }

    byte_buffer_free(&exefs);
    byte_buffer_free(&romfs);
    byte_buffer_free(&logo);
    return is_built;
}

/**
 * @brief Builds the control NCA: the NACP and the icon shown on the HOME menu.
 * @param input What the forwarder is made of.
 * @param forwarder Forwarder being built.
 * @return true on success.
 */
static bool build_control(const ForwarderInput *input, Forwarder *forwarder) {
    uint8_t *nacp = malloc(NACP_SIZE);
    if (nacp == NULL) return false;

    memcpy(nacp, input->nacp, NACP_SIZE);
    nacp_prepare_for_forwarder(nacp, forwarder->title_id, input->name, input->is_user_selected_at_launch, has_startup_logo(input));

    const ArchiveFile files[] = {
        { "control.nacp", nacp, NACP_SIZE },
        { "icon_AmericanEnglish.dat", input->icon, input->icon_size },
    };

    ByteBuffer romfs;
    byte_buffer_init(&romfs);
    bool is_built = romfs_build(files, 2, &romfs);
    free(nacp);

    if (is_built) {
        const NcaSection section = { NCA_SECTION_ROMFS, romfs.data, romfs.size, 0 };
        ByteBuffer *nca = &forwarder->ncas[FORWARDER_NCA_CONTROL];
        is_built = nca_build(NCA_CONTENT_CONTROL, forwarder->title_id, &section, 1, nca);
        if (is_built) finish_nca(input, nca, &forwarder->contents[FORWARDER_NCA_CONTROL], CONTENT_TYPE_CONTROL);
    }

    byte_buffer_free(&romfs);
    return is_built;
}

/**
 * @brief Builds the content metadata NCA, which lists the two others by their hashes.
 * @param input What the forwarder is made of.
 * @param forwarder Forwarder being built, its program and control NCAs done.
 * @return true on success.
 */
static bool build_meta(const ForwarderInput *input, Forwarder *forwarder) {
    ByteBuffer cnmt;
    ByteBuffer pfs0;
    byte_buffer_init(&cnmt);
    byte_buffer_init(&pfs0);

    char name[CNMT_NAME_LENGTH];
    snprintf(name, sizeof(name), "Application_%016llx.cnmt", (unsigned long long)forwarder->title_id);

    bool is_built = cnmt_build(forwarder->title_id, forwarder->contents, FORWARDER_NCA_META, &cnmt);
    if (is_built) {
        const ArchiveFile file = { name, cnmt.data, cnmt.size };
        is_built = pfs0_build(&file, 1, &pfs0);
    }

    if (is_built) {
        const NcaSection section = { NCA_SECTION_PFS0, pfs0.data, pfs0.size, 0 };
        ByteBuffer *nca = &forwarder->ncas[FORWARDER_NCA_META];
        is_built = nca_build(NCA_CONTENT_META, forwarder->title_id, &section, 1, nca);
        if (is_built) finish_nca(input, nca, &forwarder->contents[FORWARDER_NCA_META], CONTENT_TYPE_META);
    }

    byte_buffer_free(&cnmt);
    byte_buffer_free(&pfs0);
    return is_built;
}

uint64_t forwarder_get_title_id(const char *nro_path) {
    uint8_t hash[SHA256_SIZE];
    sha256_calculate(nro_path, strlen(nro_path), hash);
    return FORWARDER_TITLE_ID_PREFIX | (byte_read_u64(hash) & TITLE_ID_HASH_MASK);
}

bool forwarder_build(const ForwarderInput *input, Forwarder *forwarder) {
    *forwarder = (Forwarder){ 0 };
    for (int index = 0; index < FORWARDER_NCA_COUNT; index++) byte_buffer_init(&forwarder->ncas[index]);

    if (input->nro_path[0] == '\0' || input->icon_size == 0 || input->loader_nso_size == 0) return false;

    forwarder->title_id = forwarder_get_title_id(input->nro_path);
    return build_program(input, forwarder) && build_control(input, forwarder) && build_meta(input, forwarder);
}

void forwarder_free(Forwarder *forwarder) {
    for (int index = 0; index < FORWARDER_NCA_COUNT; index++) byte_buffer_free(&forwarder->ncas[index]);
}
