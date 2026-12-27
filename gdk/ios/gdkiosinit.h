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

#pragma once

#if !defined(__GDKIOS_H_INSIDE__) && !defined(GTK_COMPILATION)
#error "Only <gdk/ios/gdkios.h> can be included directly."
#endif

#include <gdk/gdk.h>

G_BEGIN_DECLS

/**
 * GdkIOSMainFunc:
 * @user_data: user data passed to gdk_ios_main()
 *
 * Callback invoked on the main thread once the UIKit application shell is
 * ready. Typically this calls gtk_init() and constructs the application UI.
 */
typedef void (*GdkIOSMainFunc) (gpointer user_data);

GDK_AVAILABLE_IN_4_26
int gdk_ios_main (int argc,
                  char **argv,
                  GdkIOSMainFunc main_func,
                  gpointer user_data);

GDK_AVAILABLE_IN_4_26
int gdk_ios_application_run (GApplication *app);

G_END_DECLS
