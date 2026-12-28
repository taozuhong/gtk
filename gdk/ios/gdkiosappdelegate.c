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

#import <QuartzCore/QuartzCore.h>
#import <UIKit/UIKit.h>
#include <dispatch/dispatch.h>

#include "gdkdebugprivate.h"

#include "gdkiosdisplay-private.h"
#include "gdkiosdnd-private.h"
#include "gdkiosevents-private.h"
#include "gdkiosinit-private.h"
#include "gdkiosview-private.h"

static UIWindow *shell_window;
static UIView *shell_view;
static gboolean shell_ready;

gboolean
_gdk_ios_shell_is_ready (void)
{
  return shell_ready;
}

gpointer
_gdk_ios_shell_get_root_view (void)
{
  return (__bridge gpointer) shell_view;
}

double
_gdk_ios_shell_get_scale (void)
{
  if (shell_window != nil)
    return shell_window.screen.scale;

  return [UIScreen mainScreen].scale;
}

void
_gdk_ios_shell_get_bounds (int *width,
                           int *height)
{
  CGRect bounds = shell_view != nil ? shell_view.bounds
                                    : [UIScreen mainScreen].bounds;

  if (width)
    *width = (int) floor (bounds.size.width);
  if (height)
    *height = (int) floor (bounds.size.height);
}

int
_gdk_ios_shell_get_refresh_milli_hz (void)
{
  NSInteger fps = UIScreen.mainScreen.maximumFramesPerSecond;

  if (fps <= 0)
    fps = 60;
  /* The cairo renderer cannot sustain full-window repaints above 60 Hz. */
  if (fps > 60)
    fps = 60;

  return (int) fps * 1000;
}

void
_gdk_ios_shell_forget_surface (GdkIOSSurface *surface)
{
  _gdk_ios_events_forget_surface (surface);
}

@interface GdkIOSViewController : UIViewController
@end

@implementation GdkIOSViewController

- (UIInterfaceOrientationMask)supportedInterfaceOrientations
{
  return UIInterfaceOrientationMaskAll;
}

- (BOOL)shouldAutorotate
{
  return YES;
}

- (BOOL)prefersStatusBarHidden
{
  return YES;
}

- (BOOL)prefersHomeIndicatorAutoHidden
{
  return YES;
}

- (void)viewDidLayoutSubviews
{
  static CGSize last_size = { 0, 0 };
  CGSize now = self.view.bounds.size;

  [super viewDidLayoutSubviews];

  if (!CGSizeEqualToSize (now, last_size))
    {
      last_size = now;
      _gdk_ios_display_bounds_changed ();
    }
}

@end

@interface GdkIOSAppDelegate : UIResponder <UIApplicationDelegate, UISceneDelegate>
@property (strong, nonatomic) UIWindow *window;
@property (strong, nonatomic) CADisplayLink *displayLink;
- (void)setupShellForScene:(UIWindowScene *)scene;
@end

@implementation GdkIOSAppDelegate

- (void)pumpGLib:(CADisplayLink *)link
{
  GMainContext *context = g_main_context_default ();

  /* Drain a bounded number of GLib sources per display-link tick: an
   * unbounded loop starves UIKit's own main run loop whenever a GLib
   * source stays permanently ready. */
  for (int i = 0; i < 1; i++)
    {
      if (!g_main_context_iteration (context, FALSE))
        break;
    }
}

- (BOOL)application:(UIApplication *)application
    didFinishLaunchingWithOptions:(NSDictionary *)launchOptions
{
  /* Point GLib/GTK at the user-visible Documents directory as $HOME so
   * cached data and file choosers use the writable app sandbox. */
  NSString *documents = [NSSearchPathForDirectoriesInDomains (
      NSDocumentDirectory, NSUserDomainMask, YES) firstObject];

  if (documents != nil)
    g_setenv ("HOME", [documents fileSystemRepresentation], TRUE);

  return YES;
}

- (UISceneConfiguration *)application:(UIApplication *)application
    configurationForConnectingSceneSession:(UISceneSession *)connectingSceneSession
                                   options:(UISceneConnectionOptions *)options
{
  UISceneConfiguration *config =
      [[UISceneConfiguration alloc] initWithName:@"GdkIOSDefaultScene"
                                     sessionRole:connectingSceneSession.role];
  config.delegateClass = [GdkIOSAppDelegate class];

  return config;
}

- (void)scene:(UIScene *)scene
    willConnectToSession:(UISceneSession *)session
                 options:(UISceneConnectionOptions *)connectionOptions
{
  if ([scene isKindOfClass:[UIWindowScene class]])
    [self setupShellForScene:(UIWindowScene *) scene];
}

- (void)setupShellForScene:(UIWindowScene *)scene
{
  self.window = [[UIWindow alloc] initWithWindowScene:scene];
  self.window.frame = scene.coordinateSpace.bounds;

  GdkIOSViewController *controller = [[GdkIOSViewController alloc] init];
  GdkIOSView *view = [[GdkIOSView alloc] initWithFrame:self.window.bounds];
  view.autoresizingMask =
      UIViewAutoresizingFlexibleWidth | UIViewAutoresizingFlexibleHeight;
  controller.view = view;

  self.window.rootViewController = controller;
  [self.window makeKeyAndVisible];
  [view becomeFirstResponder];

  shell_window = self.window;
  shell_view = view;
  shell_ready = TRUE;
  _gdk_ios_dnd_install ((__bridge gpointer) view);

  GDK_DEBUG (MISC, "iOS shell ready: %.0fx%.0f scale=%.2f",
             (double) self.window.bounds.size.width,
             (double) self.window.bounds.size.height,
             (double) shell_window.screen.scale);

  /* Drive the GLib default main context from the UIKit run loop. */
  self.displayLink = [CADisplayLink displayLinkWithTarget:self
                                                 selector:@selector (pumpGLib:)];
  [self.displayLink addToRunLoop:[NSRunLoop mainRunLoop]
                         forMode:NSRunLoopCommonModes];

  /* Enter the application's real main after UIKit is fully up. */
  dispatch_async (dispatch_get_main_queue (), ^{
    _gdk_ios_init_invoke_main ();
  });
}

@end

/* Keep UIApplicationMain next to the AppDelegate class it instantiates. */
int
_gdk_ios_run_ui_application (int argc,
                             char **argv)
{
  @autoreleasepool
  {
    return UIApplicationMain (argc, argv, nil,
                              NSStringFromClass ([GdkIOSAppDelegate class]));
  }
}
