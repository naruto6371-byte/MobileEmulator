#include "common.h"

#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "adb/adb.h"
#ifdef HAVE_V4L2
# include <libavdevice/avdevice.h>
#endif
#include <SDL3/SDL.h>

#include "cli.h"
#include "events.h"
#include "options.h"
#include "scrcpy.h"
#ifdef HAVE_USB
# include "usb/scrcpy_otg.h"
#endif
#include "util/log.h"
#include "util/net.h"
#include "util/term.h"
#include "version.h"

#ifdef _WIN32
#include <windows.h>
#include "util/str.h"
#endif

// Select only an authorized transport reporting the same hardware serial.
// Wireless debugging must already be paired; never enable legacy TCP port 5555.
static char *
find_transport(const char *identity, bool usb, char **out_identity, bool *ambiguous) {
    *ambiguous = false;
    if (!sc_adb_init()) {
        return NULL;
    }
    struct sc_intr intr;
    char *result = NULL;
    if (!sc_intr_init(&intr)) {
        sc_adb_destroy();
        return NULL;
    }
    struct sc_vec_adb_devices devices = SC_VECTOR_INITIALIZER;
    bool started = sc_adb_start_server(&intr, SC_ADB_SILENT);
    if (started && !usb) {
        sc_adb_mdns_connect(&intr, identity, SC_ADB_SILENT);
    }
    char *selected_id = NULL;
    if (started && sc_adb_list_devices(&intr, SC_ADB_SILENT, &devices)) {
        for (size_t i = 0; i < devices.size; ++i) {
            struct sc_adb_device *d = &devices.data[i];
            enum sc_adb_device_type type = sc_adb_device_get_type(d->serial);
            if (type != (usb ? SC_ADB_DEVICE_TYPE_USB : SC_ADB_DEVICE_TYPE_TCPIP)
                    || strcmp(d->state, "device")) {
                continue;
            }
            char *id = sc_adb_getprop(&intr, d->serial, "ro.serialno",
                                      SC_ADB_SILENT);
            if (!id || !*id || !strcmp(id, "unknown")
                    || (identity && strcmp(identity, id))) {
                free(id);
                continue;
            }
            // On a wireless-only start, accept an IP alias only if its
            // endpoint is advertised by the same device's TLS service.
            if (!usb && !identity
                    && !strstr(d->serial, "adb-tls-connect")
                    && !sc_adb_mdns_matches(&intr, id, d->serial,
                                            SC_ADB_SILENT)) {
                free(id);
                continue;
            }
            if (result) {
                if (!usb && !strcmp(selected_id, id)) {
                    free(id);
                    continue;
                }
                *ambiguous = true;
                free(result);
                result = NULL;
                free(id);
                break;
            }
            result = strdup(d->serial);
            if (!result) {
                free(id);
                break;
            }
            selected_id = id;
        }
    }
    if (result && out_identity) {
        *out_identity = selected_id;
    } else {
        free(selected_id);
    }
    sc_adb_devices_destroy(&devices);
    sc_intr_destroy(&intr);
    sc_adb_destroy();
    return result;
}

static enum scrcpy_exit_code
run_preferred(struct scrcpy_options *opts) {
    const char *enabled = getenv("SCRCPY_USB_FIRST");
    const char *env_serial = getenv("ANDROID_SERIAL");
    if ((enabled && strcmp(enabled, "1")) || (env_serial && *env_serial)
            || opts->serial || opts->tcpip
            || opts->select_usb || opts->select_tcpip || opts->list
            || opts->record_filename || opts->kill_adb_on_close
            || opts->new_display || opts->start_app || !opts->window
            || opts->time_limit || opts->power_off_on_close) {
        return scrcpy(opts);
    }
    char *identity = NULL;
    bool ambiguous;
    char *serial = find_transport(NULL, true, &identity, &ambiguous);
    if (!serial && !ambiguous) {
        serial = find_transport(NULL, false, &identity, &ambiguous);
    }
    if (!serial) {
        LOGE("USB-first: no unique authorized USB or paired TLS device");
        return SCRCPY_EXIT_FAILURE;
    }
    enum scrcpy_exit_code ret;
    for (;;) {
        struct scrcpy_options session = *opts;
        session.serial = serial;
        session.performance_reconnect = true;
        session.performance_identity = identity;
        bool usb = sc_adb_device_get_type(serial) == SC_ADB_DEVICE_TYPE_USB;
        // A little more audio jitter tolerance on Wi-Fi; no video buffering.
        if (!usb && !session.performance_audio_buffer_explicit
                && session.audio_codec == SC_CODEC_OPUS
                && session.audio_buffer == SC_TICK_FROM_MS(50)) {
            session.audio_buffer = SC_TICK_FROM_MS(75);
        }
#ifdef _WIN32
        if (!session.render_driver) {
            session.render_driver = "direct3d11";
        }
#endif
        if (!session.video_bit_rate) {
            const char *adaptive = getenv("SCRCPY_ADAPTIVE_BITRATE");
            // Do not override custom codec options or explicit bitrates.
            bool use_adaptive = !usb && session.video
                && session.video_source == SC_VIDEO_SOURCE_DISPLAY
                && !session.video_codec_options
                && (!adaptive || strcmp(adaptive, "0"));
            session.video_bit_rate = usb ? 24000000
                                   : use_adaptive ? 12000000 : 16000000;
            if (use_adaptive) {
                session.adaptive_video_bit_rate_max = 16000000;
                LOGI("Experimental Wi-Fi bitrate: 12 Mbit/s initially, "
                     "up to 16 Mbit/s (SCRCPY_ADAPTIVE_BITRATE=0 to disable)");
            }
        }
        if (!session.max_fps) {
            session.max_fps = "120";
        }
        ret = scrcpy(&session);
        if ((ret != SCRCPY_EXIT_DISCONNECTED
                && ret != SCRCPY_EXIT_SWITCH_USB) || !identity) {
            break;
        }
        // Preserve the last windowed geometry, not the renderer itself.
        opts->window_x = session.window_x;
        opts->window_y = session.window_y;
        opts->window_width = session.window_width;
        opts->window_height = session.window_height;
        opts->fullscreen = session.fullscreen;
        SDL_Quit();
        sc_main_thread_reset();
        char *next = NULL;
        // Bounded number of attempts; ADB calls may take longer.
        for (unsigned attempt = 0; attempt < 12 && !next; ++attempt) {
            if (attempt) {
                SDL_Delay(1000);
            }
            next = find_transport(identity, true, NULL, &ambiguous);
            if (!next && !ambiguous) {
                next = find_transport(identity, false, NULL, &ambiguous);
            }
        }
        if (!next) {
            LOGE("USB-first: reconnect attempts exhausted");
            ret = SCRCPY_EXIT_DISCONNECTED;
            break;
        }
        free(serial);
        serial = next;
        LOGI("USB-first: restarting session on authorized transport");
    }
    free(identity);
    free(serial);
    return ret;
}

static int
main_scrcpy(int argc, char *argv[]) {
#ifdef _WIN32
    // disable buffering, we want logs immediately
    // even line buffering (setvbuf() with mode _IOLBF) is not sufficient
    setbuf(stdout, NULL);
    setbuf(stderr, NULL);
#endif

    printf("scrcpy " SCRCPY_VERSION
           " <https://github.com/Genymobile/scrcpy>\n");

    struct scrcpy_cli_args args = {
        .opts = scrcpy_options_default,
        .help = false,
        .version = false,
        .pause_on_exit = SC_PAUSE_ON_EXIT_UNDEFINED,
    };

#ifndef NDEBUG
    args.opts.log_level = SC_LOG_LEVEL_DEBUG;
#endif

    enum scrcpy_exit_code ret;

    bool term_title_saved = false;

    if (!scrcpy_parse_args(&args, argc, argv)) {
        ret = SCRCPY_EXIT_FAILURE;
        goto end;
    }

    sc_set_log_level(args.opts.log_level);

    if (args.opts.update_terminal_title) {
        sc_term_save_title();
        sc_term_set_title("scrcpy");
        term_title_saved = true;
    }

    if (args.help) {
        scrcpy_print_usage(argv[0]);
        ret = SCRCPY_EXIT_SUCCESS;
        goto end;
    }

    if (args.version) {
        scrcpy_print_version();
        ret = SCRCPY_EXIT_SUCCESS;
        goto end;
    }

#ifdef HAVE_V4L2
    if (args.opts.v4l2_device) {
        avdevice_register_all();
    }
#endif

    if (!net_init()) {
        ret = SCRCPY_EXIT_FAILURE;
        goto end;
    }

    sc_log_configure();

    if (!sc_main_thread_init()) {
        ret = SCRCPY_EXIT_FAILURE;
        goto net_cleanup;
    }

#ifdef HAVE_USB
    ret = args.opts.otg ? scrcpy_otg(&args.opts) : run_preferred(&args.opts);
#else
    ret = run_preferred(&args.opts);
#endif

    sc_main_thread_destroy();

net_cleanup:
    net_cleanup();

end:
    if (args.pause_on_exit == SC_PAUSE_ON_EXIT_TRUE ||
            (args.pause_on_exit == SC_PAUSE_ON_EXIT_IF_ERROR &&
                ret != SCRCPY_EXIT_SUCCESS)) {
        printf("Press Enter to continue...\n");
        getchar();
    }

    if (term_title_saved) {
        sc_term_set_title(""); // fallback if restore is ignored
        sc_term_restore_title();
    }

    return ret;
}

int
main(int argc, char *argv[]) {
#ifndef _WIN32
    return main_scrcpy(argc, argv);
#else
    (void) argc;
    (void) argv;
    int wargc;
    wchar_t **wargv = CommandLineToArgvW(GetCommandLineW(), &wargc);
    if (!wargv) {
        LOG_OOM();
        return SCRCPY_EXIT_FAILURE;
    }

    char **argv_utf8 = malloc((wargc + 1) * sizeof(*argv_utf8));
    if (!argv_utf8) {
        LOG_OOM();
        LocalFree(wargv);
        return SCRCPY_EXIT_FAILURE;
    }

    argv_utf8[wargc] = NULL;

    for (int i = 0; i < wargc; ++i) {
        argv_utf8[i] = sc_str_from_wchars(wargv[i]);
        if (!argv_utf8[i]) {
            LOG_OOM();
            for (int j = 0; j < i; ++j) {
                free(argv_utf8[j]);
            }
            LocalFree(wargv);
            free(argv_utf8);
            return SCRCPY_EXIT_FAILURE;
        }
    }

    LocalFree(wargv);

    int ret = main_scrcpy(wargc, argv_utf8);

    for (int i = 0; i < wargc; ++i) {
        free(argv_utf8[i]);
    }
    free(argv_utf8);

    return ret;
#endif
}
