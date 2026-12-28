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

#include <gdk/ios/gdkios.h>

extern int gtk4_demo_main (int argc, char **argv);

static void
launch_gtk4_demo (gpointer user_data)
{
  char **argv = user_data;

  gtk4_demo_main (1, argv);
}

int
main (int argc, char **argv)
{
  return gdk_ios_main (argc, argv, launch_gtk4_demo, argv);
}
