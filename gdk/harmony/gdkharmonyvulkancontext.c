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
#include "gdkconfig.h"

#ifdef GDK_RENDERING_VULKAN

#include <string.h>

#include <cairo.h>

#include "gdkharmonyvulkancontext-private.h"
#include "gdkharmonydisplay-private.h"
#include "gdkharmonysurface-private.h"

/* The harmony native window owns a single CPU producer queue that is shared
 * with the cairo and GLES renderers. Vulkan therefore renders into a headless
 * swapchain and its completed image is copied back into the surface backing
 * image before the display composites all surfaces onto the native window. */
struct _GdkHarmonyVulkanContext
{
  GdkVulkanContext parent_instance;

  VkCommandPool command_pool;
  VkCommandBuffer command_buffer;
  VkBuffer readback_buffer;
  VkDeviceMemory readback_memory;
  gsize readback_size;
  uint32_t row_pitch;
  uint32_t width;
  uint32_t height;
};

struct _GdkHarmonyVulkanContextClass
{
  GdkVulkanContextClass parent_class;
};

G_DEFINE_TYPE (GdkHarmonyVulkanContext, gdk_harmony_vulkan_context, GDK_TYPE_VULKAN_CONTEXT)

static uint32_t
align_up (uint32_t value,
          uint32_t alignment)
{
  return (value + alignment - 1) / alignment * alignment;
}

static uint32_t
find_host_memory_type (VkPhysicalDevice physical_device,
                       uint32_t type_bits)
{
  VkPhysicalDeviceMemoryProperties props;

  vkGetPhysicalDeviceMemoryProperties (physical_device, &props);

  for (uint32_t i = 0; i < props.memoryTypeCount; i++)
    {
      if ((type_bits & (1 << i)) == 0)
        continue;
      if ((props.memoryTypes[i].propertyFlags &
           (VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT)) ==
          (VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT))
        return i;
    }

  return VK_MAX_MEMORY_TYPES;
}

static void
gdk_harmony_vulkan_context_release_readback (GdkHarmonyVulkanContext *self)
{
  VkDevice device = gdk_vulkan_context_get_device (GDK_VULKAN_CONTEXT (self));

  if (device == VK_NULL_HANDLE)
    return;

  if (self->readback_buffer != VK_NULL_HANDLE)
    vkDestroyBuffer (device, self->readback_buffer, NULL);
  if (self->readback_memory != VK_NULL_HANDLE)
    vkFreeMemory (device, self->readback_memory, NULL);
  if (self->command_pool != VK_NULL_HANDLE)
    vkDestroyCommandPool (device, self->command_pool, NULL);

  self->readback_buffer = VK_NULL_HANDLE;
  self->readback_memory = VK_NULL_HANDLE;
  self->command_buffer = VK_NULL_HANDLE;
  self->command_pool = VK_NULL_HANDLE;
  self->readback_size = 0;
  self->row_pitch = 0;
  self->width = 0;
  self->height = 0;
}

static gboolean
gdk_harmony_vulkan_context_ensure_readback (GdkHarmonyVulkanContext *self,
                                            uint32_t width,
                                            uint32_t height)
{
  GdkVulkanContext *context = GDK_VULKAN_CONTEXT (self);
  VkDevice device = gdk_vulkan_context_get_device (context);
  VkPhysicalDevice physical_device = gdk_vulkan_context_get_physical_device (context);
  VkPhysicalDeviceLimits limits;
  VkBufferCreateInfo buffer_info;
  VkMemoryRequirements requirements;
  VkMemoryAllocateInfo alloc_info;
  VkCommandPoolCreateInfo pool_info;
  VkCommandBufferAllocateInfo cmd_info;
  VkResult res;

  if (width == self->width && height == self->height &&
      self->readback_buffer != VK_NULL_HANDLE)
    return TRUE;

  gdk_harmony_vulkan_context_release_readback (self);

  {
    VkPhysicalDeviceProperties props;

    vkGetPhysicalDeviceProperties (physical_device, &props);
    limits = props.limits;
  }

  self->row_pitch = width * 4;
  if (limits.optimalBufferCopyRowPitchAlignment > 0)
    self->row_pitch = align_up (self->row_pitch,
                                limits.optimalBufferCopyRowPitchAlignment);
  self->readback_size = (gsize) self->row_pitch * height;
  self->width = width;
  self->height = height;

  pool_info = (VkCommandPoolCreateInfo) {
    .sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO,
    .queueFamilyIndex = gdk_vulkan_context_get_queue_family_index (context),
    .flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT,
  };
  res = vkCreateCommandPool (device, &pool_info, NULL, &self->command_pool);
  if (res != VK_SUCCESS)
    return FALSE;

  cmd_info = (VkCommandBufferAllocateInfo) {
    .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO,
    .commandPool = self->command_pool,
    .level = VK_COMMAND_BUFFER_LEVEL_PRIMARY,
    .commandBufferCount = 1,
  };
  res = vkAllocateCommandBuffers (device, &cmd_info, &self->command_buffer);
  if (res != VK_SUCCESS)
    return FALSE;

  buffer_info = (VkBufferCreateInfo) {
    .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,
    .size = self->readback_size,
    .usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT,
    .sharingMode = VK_SHARING_MODE_EXCLUSIVE,
  };
  res = vkCreateBuffer (device, &buffer_info, NULL, &self->readback_buffer);
  if (res != VK_SUCCESS)
    return FALSE;

  vkGetBufferMemoryRequirements (device, self->readback_buffer, &requirements);
  {
    uint32_t memory_type = find_host_memory_type (physical_device, requirements.memoryTypeBits);

    if (memory_type == VK_MAX_MEMORY_TYPES)
      return FALSE;

    alloc_info = (VkMemoryAllocateInfo) {
      .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO,
      .allocationSize = requirements.size,
      .memoryTypeIndex = memory_type,
    };
  }
  res = vkAllocateMemory (device, &alloc_info, NULL, &self->readback_memory);
  if (res != VK_SUCCESS)
    return FALSE;

  res = vkBindBufferMemory (device, self->readback_buffer, self->readback_memory, 0);
  if (res != VK_SUCCESS)
    return FALSE;

  return TRUE;
}

static VkResult
gdk_harmony_vulkan_context_create_surface (GdkVulkanContext *context,
                                           VkSurfaceKHR *surface)
{
  PFN_vkCreateHeadlessSurfaceEXT create_headless_surface;
  VkInstance instance = gdk_vulkan_context_get_instance (context);

  create_headless_surface =
    (PFN_vkCreateHeadlessSurfaceEXT) vkGetInstanceProcAddr (instance, "vkCreateHeadlessSurfaceEXT");
  if (create_headless_surface == NULL)
    return VK_ERROR_EXTENSION_NOT_PRESENT;

  return create_headless_surface (instance,
                                  &(VkHeadlessSurfaceCreateInfoEXT) {
                                    .sType = VK_STRUCTURE_TYPE_HEADLESS_SURFACE_CREATE_INFO_EXT,
                                  },
                                  NULL,
                                  surface);
}

static void
gdk_harmony_vulkan_context_copy_rows (GdkHarmonyVulkanContext *self,
                                      cairo_surface_t *target,
                                      const unsigned char *src,
                                      VkFormat format)
{
  unsigned char *dst = cairo_image_surface_get_data (target);
  int stride = cairo_image_surface_get_stride (target);
  int width = cairo_image_surface_get_width (target);
  int height = cairo_image_surface_get_height (target);
  gboolean swap_rb = (format == VK_FORMAT_R8G8B8A8_UNORM ||
                      format == VK_FORMAT_R8G8B8A8_SRGB);

  for (int row = 0; row < height; row++)
    {
      const unsigned char *s = src + (gsize) row * self->row_pitch;
      unsigned char *d = dst + (gsize) row * stride;

      if (swap_rb)
        {
          for (int col = 0; col < width; col++)
            {
              d[col * 4 + 0] = s[col * 4 + 2];
              d[col * 4 + 1] = s[col * 4 + 1];
              d[col * 4 + 2] = s[col * 4 + 0];
              d[col * 4 + 3] = s[col * 4 + 3];
            }
        }
      else
        memcpy (d, s, (gsize) width * 4);
    }
}

static void
gdk_harmony_vulkan_context_end_frame (GdkDrawContext *draw_context,
                                      GdkDrawContextFrame *frame,
                                      gpointer context_data)
{
  GdkHarmonyVulkanContext *self = GDK_HARMONY_VULKAN_CONTEXT (draw_context);
  GdkVulkanContext *vulkan_context = GDK_VULKAN_CONTEXT (draw_context);
  GdkSurface *surface = gdk_draw_context_get_surface (draw_context);
  guint width, height;
  uint32_t image_index;
  VkImage image;
  VkFormat format;
  VkDevice device;
  VkQueue queue;
  VkSubmitInfo submit_info;
  VkBufferImageCopy copy_region;
  VkImageMemoryBarrier barrier;
  VkResult res;
  void *mapped = NULL;
  cairo_surface_t *buffer;

  if (surface == NULL)
    {
      GDK_DRAW_CONTEXT_CLASS (gdk_harmony_vulkan_context_parent_class)->end_frame (draw_context,
                                                                                  frame,
                                                                                  context_data);
      return;
    }

  gdk_draw_context_get_buffer_size (draw_context, &width, &height);
  if (width == 0 || height == 0)
    {
      GDK_DRAW_CONTEXT_CLASS (gdk_harmony_vulkan_context_parent_class)->end_frame (draw_context,
                                                                                  frame,
                                                                                  context_data);
      return;
    }

  /* The frame's present may be reset synchronously by the parent end_frame()
   * when the headless surface completes immediately, so capture the swapchain
   * image before chaining up. */
  image_index = gdk_vulkan_context_frame_get_image_index ((GdkVulkanContextFrame *) frame);
  image = gdk_vulkan_context_get_image (vulkan_context, image_index);
  format = gdk_vulkan_context_get_image_format (vulkan_context);
  device = gdk_vulkan_context_get_device (vulkan_context);
  queue = gdk_vulkan_context_get_queue (vulkan_context);

  GDK_DRAW_CONTEXT_CLASS (gdk_harmony_vulkan_context_parent_class)->end_frame (draw_context,
                                                                              frame,
                                                                              context_data);

  if (image == VK_NULL_HANDLE || device == VK_NULL_HANDLE || queue == VK_NULL_HANDLE)
    return;

  if (!gdk_harmony_vulkan_context_ensure_readback (self, width, height))
    return;

  res = vkResetCommandBuffer (self->command_buffer, 0);
  if (res != VK_SUCCESS)
    return;

  copy_region = (VkBufferImageCopy) {
    .bufferOffset = 0,
    .bufferRowLength = self->row_pitch / 4,
    .bufferImageHeight = 0,
    .imageSubresource = {
      .aspectMask = VK_IMAGE_ASPECT_COLOR_BIT,
      .mipLevel = 0,
      .baseArrayLayer = 0,
      .layerCount = 1,
    },
    .imageOffset = { 0, 0, 0 },
    .imageExtent = { width, height, 1 },
  };

  res = vkBeginCommandBuffer (self->command_buffer,
                              &(VkCommandBufferBeginInfo) {
                                .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO,
                                .flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT,
                              });
  if (res != VK_SUCCESS)
    return;

  barrier = (VkImageMemoryBarrier) {
    .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
    .srcAccessMask = 0,
    .dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT,
    .oldLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR,
    .newLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
    .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
    .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
    .image = image,
    .subresourceRange = {
      .aspectMask = VK_IMAGE_ASPECT_COLOR_BIT,
      .baseMipLevel = 0,
      .levelCount = 1,
      .baseArrayLayer = 0,
      .layerCount = 1,
    },
  };
  vkCmdPipelineBarrier (self->command_buffer,
                        VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT,
                        VK_PIPELINE_STAGE_TRANSFER_BIT,
                        0, 0, NULL, 0, NULL, 1, &barrier);

  vkCmdCopyImageToBuffer (self->command_buffer, image,
                          VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                          self->readback_buffer, 1, &copy_region);

  barrier.srcAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
  barrier.dstAccessMask = 0;
  barrier.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
  barrier.newLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
  vkCmdPipelineBarrier (self->command_buffer,
                        VK_PIPELINE_STAGE_TRANSFER_BIT,
                        VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
                        0, 0, NULL, 0, NULL, 1, &barrier);

  res = vkEndCommandBuffer (self->command_buffer);
  if (res != VK_SUCCESS)
    return;

  submit_info = (VkSubmitInfo) {
    .sType = VK_STRUCTURE_TYPE_SUBMIT_INFO,
    .commandBufferCount = 1,
    .pCommandBuffers = &self->command_buffer,
  };
  res = vkQueueSubmit (queue, 1, &submit_info, VK_NULL_HANDLE);
  if (res != VK_SUCCESS)
    return;
  if (vkQueueWaitIdle (queue) != VK_SUCCESS)
    return;

  buffer = _gdk_harmony_surface_ensure_buffer (GDK_HARMONY_SURFACE (surface), width, height);
  if (buffer == NULL)
    return;

  res = vkMapMemory (device, self->readback_memory, 0, self->readback_size, 0, &mapped);
  if (res != VK_SUCCESS)
    return;

  cairo_surface_flush (buffer);
  gdk_harmony_vulkan_context_copy_rows (self, buffer, mapped, format);
  cairo_surface_mark_dirty (buffer);
  vkUnmapMemory (device, self->readback_memory);

  _gdk_harmony_display_schedule_present (GDK_HARMONY_DISPLAY (
    gdk_draw_context_get_display (draw_context)));
}

static void
gdk_harmony_vulkan_context_finalize (GObject *object)
{
  GdkHarmonyVulkanContext *self = GDK_HARMONY_VULKAN_CONTEXT (object);

  gdk_harmony_vulkan_context_release_readback (self);

  G_OBJECT_CLASS (gdk_harmony_vulkan_context_parent_class)->finalize (object);
}

static void
gdk_harmony_vulkan_context_class_init (GdkHarmonyVulkanContextClass *klass)
{
  GObjectClass *object_class = G_OBJECT_CLASS (klass);
  GdkDrawContextClass *draw_context_class = GDK_DRAW_CONTEXT_CLASS (klass);
  GdkVulkanContextClass *vulkan_context_class = GDK_VULKAN_CONTEXT_CLASS (klass);

  object_class->finalize = gdk_harmony_vulkan_context_finalize;

  draw_context_class->end_frame = gdk_harmony_vulkan_context_end_frame;

  vulkan_context_class->create_surface = gdk_harmony_vulkan_context_create_surface;
}

static void
gdk_harmony_vulkan_context_init (GdkHarmonyVulkanContext *self)
{
}

#endif /* GDK_RENDERING_VULKAN */
