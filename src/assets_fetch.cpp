#include "assets_fetch.h"

#include <stdio.h>
#include <string.h>
#include <stdlib.h>

#include "SDL.h"
#include "rap.h"
#include "loadsave.h"

#include "miniz.h"

#ifdef _WIN32
#include <io.h>
#include <windows.h>
#include <process.h>
#include <urlmon.h>
#pragma comment(lib, "urlmon.lib")
#else
#include <unistd.h>
#include <errno.h>
#endif

#ifndef PATH_MAX
#define PATH_MAX 4096
#endif

/* Shareware package hosted by DOS Games Archive (not redistributed with Raptor). */
static const char *kInfoPageUrl =
    "https://www.dosgamesarchive.com/download/raptor-call-of-the-shadows";
static const char *kZipDownloadUrl =
    "https://image.dosgamesarchive.com/games/raptor12.zip";

/* The shareware 1.2 data files. Older versions don't work with this port, so
 * nothing else is installed, whatever the download contains. */
static const struct { const char *name, *lower; mz_uint64 size; mz_uint32 crc; } kShareware[2] = {
    { "FILE0000.GLB", "file0000.glb", 575577, 0x6a5b5904u },
    { "FILE0001.GLB", "file0001.glb", 4027556, 0x2d5af23fu },
};

static int
file_exists_cwd_or_path(const char *upper, const char *lower)
{
    if (!access(upper, 0) || !access(lower, 0))
        return 1;
    if (RAP_CheckFileInPath(upper) || RAP_CheckFileInPath(lower))
        return 1;
    return 0;
}

int
RAP_HasGameData(void)
{
    int loop;
    int numfiles = 0;

    memset(gameflag, 0, sizeof(gameflag));
    reg_flag = 0;

    if (file_exists_cwd_or_path("FILE0001.GLB", "file0001.glb"))
        gameflag[0] = 1;

    if (file_exists_cwd_or_path("FILE0002.GLB", "file0002.glb"))
        gameflag[1] = 1;

    if (file_exists_cwd_or_path("FILE0003.GLB", "file0003.glb") &&
        file_exists_cwd_or_path("FILE0004.GLB", "file0004.glb"))
    {
        gameflag[2] = 1;
        gameflag[3] = 1;
    }

    if (gameflag[1] + gameflag[2])
        reg_flag = 1;

    for (loop = 0; loop < 4; loop++)
    {
        if (gameflag[loop])
            numfiles++;
    }

    if (!file_exists_cwd_or_path("FILE0000.GLB", "file0000.glb"))
        return 0;

    return numfiles > 0;
}

static void
build_path(char *out, size_t out_sz, const char *dir, const char *name)
{
    if (dir && dir[0])
        snprintf(out, out_sz, "%s%s", dir, name);
    else
        snprintf(out, out_sz, "%s", name);
}

static int
download_url_to_file(const char *url, const char *dest)
{
#ifdef _WIN32
    HRESULT hr = URLDownloadToFileA(NULL, url, dest, 0, NULL);
    return SUCCEEDED(hr);
#else
    char cmd[PATH_MAX * 2 + 256];
    int rc;

    /* Prefer curl; fall back to wget. Paths come from our temp/pref dirs. */
    snprintf(cmd, sizeof(cmd),
             "curl -fsSL --connect-timeout 30 --retry 2 -o \"%s\" \"%s\"",
             dest, url);
    rc = system(cmd);
    if (rc == 0)
        return 1;

    snprintf(cmd, sizeof(cmd),
             "wget -q -O \"%s\" \"%s\"",
             dest, url);
    rc = system(cmd);
    return rc == 0;
#endif
}

static int
extract_shareware_glb(mz_zip_archive *zip, int which, const char *out)
{
    static const char *dirs[2] = { "", "RAPTOR/" };
    mz_zip_archive_file_stat stat;
    char name[64];

    for (int i = 0; i < 2; i++)
    {
        snprintf(name, sizeof(name), "%s%s", dirs[i], kShareware[which].name);
        int index = mz_zip_reader_locate_file(zip, name, NULL, 0);
        if (index < 0)
            continue;
        if (!mz_zip_reader_file_stat(zip, (mz_uint)index, &stat)
            || stat.m_uncomp_size != kShareware[which].size || stat.m_crc32 != kShareware[which].crc)
        {
            printf("assets_fetch: %s is not the shareware 1.2 file\n", name);
            return 0;
        }
        // Checks the contents against the CRC as well.
        return mz_zip_reader_extract_to_file(zip, (mz_uint)index, out, 0);
    }
    printf("assets_fetch: %s not found in archive\n", kShareware[which].name);
    return 0;
}

/* Puts a finished file in place, but never over one that has appeared meanwhile.
 * Returns 1 when the name holds a complete file afterwards. */
static int
move_without_replacing(const char *from, const char *to)
{
#ifdef _WIN32
    if (!MoveFileA(from, to) && GetLastError() != ERROR_ALREADY_EXISTS)     // doesn't replace
        return 0;
#else
    if (link(from, to) != 0 && errno != EEXIST)
    {
        // No hard links here (FAT, some network drives): copy, still without replacing.
        char buf[65536];
        size_t n;
        FILE *in = fopen(from, "rb"), *out = fopen(to, "wbx");
        int ok = in && out;
        while (ok && (n = fread(buf, 1, sizeof(buf), in)) > 0)
            ok = fwrite(buf, 1, n, out) == n;
        ok = ok && !ferror(in);
        if (in)
            fclose(in);
        if (out && fclose(out) != 0)
            ok = 0;
        if (out && !ok)
            remove(to);
        if (!ok)
            return 0;
    }
#endif
    remove(from);
    return 1;
}

/* Installs the data files that are missing. Everything is extracted and checked
 * under temporary names first, and files the user already has are never touched. */
static int
install_shareware_glbs(const char *zip_path, const char *dest_dir)
{
    mz_zip_archive zip;
    char part[2][PATH_MAX], out[PATH_MAX], name[64];
    int ok = 1, wanted[2], i;

    memset(&zip, 0, sizeof(zip));
    if (!mz_zip_reader_init_file(&zip, zip_path, 0))
    {
        printf("assets_fetch: failed to open zip '%s'\n", zip_path);
        return 0;
    }

    for (i = 0; i < 2; i++)
    {
        wanted[i] = !file_exists_cwd_or_path(kShareware[i].name, kShareware[i].lower);
        snprintf(name, sizeof(name), "FILE000%d.%d.part", i, (int)getpid());
        build_path(part[i], sizeof(part[i]), dest_dir, name);
        if (ok && wanted[i])
            ok = extract_shareware_glb(&zip, i, part[i]);
    }
    mz_zip_reader_end(&zip);

    for (i = 0; i < 2; i++)
    {
        if (!wanted[i])
            continue;
        build_path(out, sizeof(out), dest_dir, kShareware[i].name);
        if (ok)
            ok = move_without_replacing(part[i], out);
        if (!ok)
            remove(part[i]);
    }
    if (ok)
        printf("assets_fetch: installed shareware data to %s\n", dest_dir);
    return ok;
}

#ifdef RAPTOR_TESTING
int RAP_TestMove(const char *from, const char *to) { return move_without_replacing(from, to); }
int RAP_TestInstallShareware(const char *zip_path, const char *dest_dir)
{
    return install_shareware_glbs(zip_path, dest_dir);
}
#endif

static int
prompt_missing_assets(int *button_id)
{
    const SDL_MessageBoxButtonData buttons[] = {
        { SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT, 0, "Download shareware" },
        { 0, 1, "View download page" },
        { SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT, 2, "Quit" },
    };
    const SDL_MessageBoxData box = {
        SDL_MESSAGEBOX_WARNING,
        NULL,
        "Raptor — game data missing",
        "Required GLB game data files were not found.\n\n"
        "Raptor does not bundle original assets for licensing reasons.\n"
        "You can download the freeware/shareware data (FILE0000.GLB and "
        "FILE0001.GLB) from DOS Games Archive, or open that page in your "
        "browser and install the files yourself.\n\n"
        "Download location after install:\n"
        "  the Raptor data directory (SDL pref path)",
        SDL_arraysize(buttons),
        buttons,
        NULL
    };

    return SDL_ShowMessageBox(&box, button_id) == 0;
}

static int
download_and_install(void)
{
    const char *dest_dir = RAP_GetPath();
    char zip_path[PATH_MAX];
    char tmp_dir[PATH_MAX];
    char name[64];
    int ok = 0;

    if (!dest_dir || !dest_dir[0])
    {
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Raptor",
            "Could not determine the Raptor data directory.", NULL);
        return 0;
    }

    snprintf(tmp_dir, sizeof(tmp_dir), "%s", dest_dir);
    snprintf(name, sizeof(name), "raptor12.%d.part", (int)getpid());
    build_path(zip_path, sizeof(zip_path), tmp_dir, name);

    printf("assets_fetch: downloading shareware package...\n");
    printf("assets_fetch: %s\n", kZipDownloadUrl);
    fflush(stdout);

    if (!download_url_to_file(kZipDownloadUrl, zip_path))
    {
        remove(zip_path);
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Raptor",
            "Download failed.\n\n"
            "Check your network connection, or open the download page "
            "and install FILE0000.GLB / FILE0001.GLB manually.",
            NULL);
        return 0;
    }

    ok = install_shareware_glbs(zip_path, dest_dir);
    remove(zip_path);

    if (!ok)
    {
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Raptor",
            "The download did not contain the shareware 1.2 data files.\n\n"
            "Open the download page and install FILE0000.GLB / FILE0001.GLB "
            "manually.",
            NULL);
        return 0;
    }

    if (!RAP_HasGameData())
    {
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Raptor",
            "GLB files were written but still could not be validated.",
            NULL);
        return 0;
    }

    if (getenv("RAPTOR_AUTO_FETCH_ASSETS") == NULL)
    {
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_INFORMATION, "Raptor",
            "Shareware game data installed successfully.",
            NULL);
    }
    else
    {
        printf("assets_fetch: shareware game data installed successfully.\n");
    }
    return 1;
}

int
RAP_OfferAssetDownload(void)
{
#if defined(__ANDROID__)
    {
        int button_id = 2;
        const SDL_MessageBoxButtonData buttons[] = {
            { SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT, 1, "Open download page" },
            { SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT, 2, "Quit" },
        };
        const SDL_MessageBoxData box = {
            SDL_MESSAGEBOX_WARNING,
            NULL,
            "Raptor — game data missing",
            "Required GLB game data files were not found.\n\n"
            "Please copy FILE0000.GLB and FILE0001.GLB (shareware) into the "
            "Raptor data directory, or open the DOS Games Archive page.",
            SDL_arraysize(buttons),
            buttons,
            NULL
        };
        if (SDL_ShowMessageBox(&box, &button_id) == 0 && button_id == 1)
            SDL_OpenURL(kInfoPageUrl);
        return 0;
    }
#else
    /* Non-interactive fetch for scripts/CI: RAPTOR_AUTO_FETCH_ASSETS=1 */
    if (getenv("RAPTOR_AUTO_FETCH_ASSETS") != NULL)
        return download_and_install();

    for (;;)
    {
        int button_id = 2;

        if (!prompt_missing_assets(&button_id))
            return 0;

        if (button_id == 1)
        {
            if (SDL_OpenURL(kInfoPageUrl) != 0)
            {
                printf("assets_fetch: SDL_OpenURL failed: %s\n", SDL_GetError());
                SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_INFORMATION, "Raptor",
                    kInfoPageUrl, NULL);
            }
            continue;
        }

        if (button_id == 0)
            return download_and_install();

        return 0;
    }
#endif
}
