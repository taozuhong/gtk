/*
 * Copyright (c) 2026 The GTK Team
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation; either
 * version 2.1 of the License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public
 * License along with this library. If not, see <http://www.gnu.org/licenses/>.
 *
 * SPDX-License-Identifier: LGPL-2.1-or-later
 */

#include "config.h"

#import <UIKit/UIKit.h>

#include "gdkiosdisplay-private.h"
#include "gdkiosinit-private.h"

static GdkIOSMainFunc user_main_func;
static gpointer user_main_data;

void
_gdk_ios_init_invoke_main (void)
{
  if (user_main_func != NULL)
    user_main_func (user_main_data);
}

/* iOS applications launch with an empty environment and inside a read-only
 * app bundle. Point GLib/GTK at the writable sandbox directories and at the
 * bundled data (GSettings schemas, icons, fonts, locales) before gtk_init(). */
void
_gdk_ios_init_bootstrap_environment (void)
{
  NSString *resources = [[NSBundle mainBundle] resourcePath];
  NSString *documents = [NSSearchPathForDirectoriesInDomains (
      NSDocumentDirectory, NSUserDomainMask, YES) firstObject];
  NSString *caches = [NSSearchPathForDirectoriesInDomains (
      NSCachesDirectory, NSUserDomainMask, YES) firstObject];
  NSString *share = [resources stringByAppendingPathComponent:@"share"];
  NSString *fonts = [resources stringByAppendingPathComponent:@"fonts"];
  NSString *pixbuf_cache =
      [resources stringByAppendingPathComponent:@"etc/gdk-pixbuf-2.0/2.10.0/loaders.cache"];
  NSFileManager *file_manager = [NSFileManager defaultManager];

  if (documents != nil)
    g_setenv ("HOME", [documents fileSystemRepresentation], TRUE);

  g_setenv ("XDG_DATA_DIRS", share.UTF8String, FALSE);
  g_setenv ("GSETTINGS_SCHEMA_DIR",
            [share stringByAppendingPathComponent:@"glib-2.0/schemas"].UTF8String,
            FALSE);
  if (caches != nil)
    {
      g_setenv ("XDG_CACHE_HOME", caches.UTF8String, FALSE);
      g_setenv ("XDG_CONFIG_HOME",
                [caches stringByAppendingPathComponent:@"config"].UTF8String,
                FALSE);
      g_setenv ("XDG_DATA_HOME",
                [caches stringByAppendingPathComponent:@"data"].UTF8String,
                FALSE);

      /* Generate a fontconfig configuration with absolute bundle paths,
       * since the app bundle location is only known at runtime. */
      NSString *fontcache = [caches stringByAppendingPathComponent:@"fontconfig"];
      NSString *fonts_conf = [caches stringByAppendingPathComponent:@"fonts.conf"];

      [file_manager createDirectoryAtPath:fontcache
              withIntermediateDirectories:YES
                               attributes:nil
                                    error:NULL];
      [file_manager createDirectoryAtPath:[caches stringByAppendingPathComponent:@"config"]
              withIntermediateDirectories:YES
                               attributes:nil
                                    error:NULL];
      [file_manager createDirectoryAtPath:[caches stringByAppendingPathComponent:@"data"]
              withIntermediateDirectories:YES
                               attributes:nil
                                    error:NULL];
      NSString *config = [NSString stringWithFormat:
                                       @"<?xml version=\"1.0\"?>\n"
                                        "<!DOCTYPE fontconfig SYSTEM \"urn:fontconfig:fonts.dtd\">\n"
                                        "<fontconfig>\n"
                                        "  <dir>/System/Library/Fonts</dir>\n"
                                        "  <dir>/System/Library/Fonts/Supplemental</dir>\n"
                                        "  <dir>%@</dir>\n"
                                        "  <cachedir>%@</cachedir>\n"
                                        "  <alias><family>sans-serif</family><prefer>"
                                        "<family>DejaVu Sans</family>"
                                        "<family>WenQuanYi Micro Hei</family>"
                                        "</prefer></alias>\n"
                                        "  <alias><family>serif</family><prefer>"
                                        "<family>DejaVu Serif</family>"
                                        "</prefer></alias>\n"
                                        "  <alias><family>monospace</family><prefer>"
                                        "<family>DejaVu Sans Mono</family>"
                                        "</prefer></alias>\n"
                                        "</fontconfig>\n",
                                       fonts, fontcache];
      [config writeToFile:fonts_conf
               atomically:YES
                 encoding:NSUTF8StringEncoding
                    error:NULL];
      g_setenv ("FONTCONFIG_FILE", [fonts_conf fileSystemRepresentation], TRUE);
    }

  if ([file_manager fileExistsAtPath:pixbuf_cache])
    g_setenv ("GDK_PIXBUF_MODULE_FILE", [pixbuf_cache fileSystemRepresentation], TRUE);

  /* Only select the iOS backend by default; an explicit GDK_BACKEND from
   * the caller or test harness always wins. */
  g_setenv ("GDK_BACKEND", "ios", FALSE);
}

/**
 * gdk_ios_main:
 * @argc: the argument count
 * @argv: the argument vector
 * @main_func: callback to run once the UIKit shell is initialized
 * @user_data: user data passed to @main_func
 *
 * Boots UIKit and enters the application main run loop. UIKit owns main()
 * on iOS, so applications must call this function instead of directly
 * invoking gtk_init() from main(). @main_func is called on the main thread
 * after the UIKit window and root view exist; it should call gtk_init()
 * and create the application UI.
 *
 * The GLib default main context is pumped from the UIKit run loop, so GTK
 * and the application run on the same thread as UIKit.
 *
 * Returns: the exit status of UIApplicationMain()
 *
 * Since: 4.26
 */
int
gdk_ios_main (int argc,
              char **argv,
              GdkIOSMainFunc main_func,
              gpointer user_data)
{
  user_main_func = main_func;
  user_main_data = user_data;

  _gdk_ios_init_bootstrap_environment ();

  return _gdk_ios_run_ui_application (argc, argv);
}

/**
 * gdk_ios_application_run:
 * @app: a `GApplication`
 *
 * Registers and activates @app without entering a blocking `GMainLoop`,
 * which would stall UIKit's main run loop. The UIKit display-link pump
 * drives the GLib default main context instead. Use this in place of
 * g_application_run() in iOS applications.
 *
 * Returns: 0 on success, 1 if registration failed
 *
 * Since: 4.26
 */
int
gdk_ios_application_run (GApplication *app)
{
  GError *error = NULL;

  g_return_val_if_fail (G_IS_APPLICATION (app), 1);

  if (!g_application_register (app, NULL, &error))
    {
      g_critical ("Failed to register application: %s",
                  error != NULL ? error->message : "unknown error");
      g_clear_error (&error);
      return 1;
    }

  g_application_activate (app);
  /* Keep the application alive for the lifetime of the UIKit run loop. */
  g_object_ref (app);

  return 0;
}
