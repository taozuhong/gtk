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

#include <stdbool.h>

#import <CoreGraphics/CoreGraphics.h>
#import <Foundation/Foundation.h>

#include "gdkiosutils-private.h"

/* Cairo's CAIRO_FORMAT_ARGB32 surface is premultiplied BGRA on little-endian
 * architectures, which matches CGImage with byte order 32 little and alpha
 * first (kCGBitmapAlphaInfoMask = kCGImageAlphaPremultipliedFirst). */
gpointer
_gdk_ios_utils_create_cg_image (cairo_surface_t *surface)
{
  int width;
  int height;
  int stride;
  const unsigned char *data;
  CFDataRef pixel_data;
  CGDataProviderRef provider;
  CGColorSpaceRef color_space;
  CGImageRef image;

  if (surface == NULL || cairo_surface_get_type (surface) != CAIRO_SURFACE_TYPE_IMAGE)
    return NULL;

  cairo_surface_flush (surface);
  width = cairo_image_surface_get_width (surface);
  height = cairo_image_surface_get_height (surface);
  stride = cairo_image_surface_get_stride (surface);
  data = cairo_image_surface_get_data (surface);

  if (width <= 0 || height <= 0 || stride <= 0 || data == NULL)
    return NULL;

  /* The cairo buffer is reused on the next frame, so CGImage must own a
   * copy of the pixels (CFDataCreate copies). */
  pixel_data = CFDataCreate (NULL, (const UInt8 *) data, (CFIndex) stride * height);
  provider = CGDataProviderCreateWithCFData (pixel_data);
  CFRelease (pixel_data);

  color_space = CGColorSpaceCreateDeviceRGB ();
  image = CGImageCreate (width, height,
                         8, 32, stride, color_space,
                         (CGBitmapInfo) (kCGBitmapByteOrder32Little |
                                         kCGImageAlphaPremultipliedFirst),
                         provider, NULL, false, kCGRenderingIntentDefault);
  CGColorSpaceRelease (color_space);
  CGDataProviderRelease (provider);

  return image;
}
