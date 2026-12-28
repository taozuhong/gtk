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

#include <math.h>

#include "gdkiosevents-private.h"
#include "gdkioskeysyms-private.h"
#include "gdkiosview-private.h"

/* UIKit -> GDK input translation on the fullscreen root view:
 *  - hover / pointer motion      -> motion events
 *  - mouse or trackpad click     -> button 1 (secondary -> button 3)
 *  - trackpad two-finger scroll  -> smooth scroll events
 *  - single touch                -> button 1 press / motion / release
 *  - two-finger touch drag       -> smooth scroll events
 *  - pinch                       -> zoom scroll (CONTROL mask)
 *  - hardware keyboard           -> key press / release
 */

static gboolean touch1_down;
static gboolean multi_touch_active;
static UIGestureRecognizer *two_finger_pan_recognizer;
static UIGestureRecognizer *pinch_recognizer;

@implementation GdkIOSView

- (instancetype)initWithFrame:(CGRect)frame
{
  self = [super initWithFrame:frame];
  if (self != nil)
    {
      self.multipleTouchEnabled = YES;
      self.backgroundColor = [UIColor clearColor];

      UIHoverGestureRecognizer *hover =
          [[UIHoverGestureRecognizer alloc] initWithTarget:self
                                                    action:@selector (onHover:)];
      [self addGestureRecognizer:hover];

      UIPanGestureRecognizer *scroll =
          [[UIPanGestureRecognizer alloc] initWithTarget:self
                                                  action:@selector (onScroll:)];
      scroll.allowedScrollTypesMask = UIScrollTypeMaskAll;
      scroll.allowedTouchTypes = @[]; /* scroll-typed input only */
      scroll.maximumNumberOfTouches = 0;
      [self addGestureRecognizer:scroll];

      UIPanGestureRecognizer *two_pan =
          [[UIPanGestureRecognizer alloc] initWithTarget:self
                                                  action:@selector (onTwoFingerPan:)];
      two_pan.minimumNumberOfTouches = 2;
      two_pan.maximumNumberOfTouches = 2;
      two_pan.allowedTouchTypes = @[ @(UITouchTypeDirect) ];
      two_pan.delegate = self;
      [self addGestureRecognizer:two_pan];

      UIPinchGestureRecognizer *pinch =
          [[UIPinchGestureRecognizer alloc] initWithTarget:self
                                                    action:@selector (onPinch:)];
      pinch.allowedTouchTypes = @[ @(UITouchTypeDirect),
                                   @(UITouchTypeIndirectPointer) ];
      pinch.delegate = self;
      [self addGestureRecognizer:pinch];

      /* Pan and pinch are mutually exclusive: whichever crosses its
       * threshold first owns the two-finger gesture. */
      two_finger_pan_recognizer = two_pan;
      pinch_recognizer = pinch;
    }

  return self;
}

- (BOOL)canBecomeFirstResponder
{
  return YES;
}

- (BOOL)gestureRecognizer:(UIGestureRecognizer *)gestureRecognizer
    shouldRecognizeSimultaneouslyWithGestureRecognizer:
        (UIGestureRecognizer *)otherGestureRecognizer
{
  if ((gestureRecognizer == two_finger_pan_recognizer &&
       otherGestureRecognizer == pinch_recognizer) ||
      (gestureRecognizer == pinch_recognizer &&
       otherGestureRecognizer == two_finger_pan_recognizer))
    return NO;

  return YES;
}

static NSUInteger
live_touch_count (UIEvent *event)
{
  NSUInteger count = 0;

  for (UITouch *touch in event.allTouches)
    if (touch.phase != UITouchPhaseEnded &&
        touch.phase != UITouchPhaseCancelled)
      count++;

  return count;
}

- (void)onHover:(UIHoverGestureRecognizer *)recognizer
{
  CGPoint p = [recognizer locationInView:self];

  _gdk_ios_events_deliver_motion (p.x, p.y);
}

- (void)onScroll:(UIPanGestureRecognizer *)recognizer
{
  CGPoint translation = [recognizer translationInView:self];
  gboolean is_stop = (recognizer.state == UIGestureRecognizerStateEnded ||
                      recognizer.state == UIGestureRecognizerStateCancelled);

  [recognizer setTranslation:CGPointZero inView:self];
  /* GDK scroll deltas: positive = content moves up/left. */
  _gdk_ios_events_deliver_scroll (-translation.x, -translation.y,
                                  is_stop, FALSE);
}

- (void)onTwoFingerPan:(UIPanGestureRecognizer *)recognizer
{
  CGPoint translation = [recognizer translationInView:self];
  CGPoint centroid = [recognizer locationInView:self];
  gboolean is_stop = (recognizer.state == UIGestureRecognizerStateEnded ||
                      recognizer.state == UIGestureRecognizerStateCancelled ||
                      recognizer.state == UIGestureRecognizerStateFailed);

  [recognizer setTranslation:CGPointZero inView:self];

  switch (recognizer.state)
    {
    case UIGestureRecognizerStateBegan:
      multi_touch_active = TRUE;
      _gdk_ios_events_deliver_motion (centroid.x, centroid.y);
      break;
    case UIGestureRecognizerStateChanged:
      _gdk_ios_events_deliver_motion (centroid.x, centroid.y);
      _gdk_ios_events_deliver_scroll (-translation.x, -translation.y,
                                      FALSE, FALSE);
      break;
    case UIGestureRecognizerStateEnded:
    case UIGestureRecognizerStateCancelled:
    case UIGestureRecognizerStateFailed:
      _gdk_ios_events_deliver_scroll (-translation.x, -translation.y,
                                      is_stop, FALSE);
      multi_touch_active = FALSE;
      break;
    case UIGestureRecognizerStatePossible:
    default:
      break;
    }
}

- (void)onPinch:(UIPinchGestureRecognizer *)recognizer
{
  CGPoint centroid = [recognizer locationInView:self];
  double ratio;
  double dy;

  if (recognizer.state == UIGestureRecognizerStateBegan)
    {
      multi_touch_active = TRUE;
      return;
    }
  if (recognizer.state == UIGestureRecognizerStateEnded ||
      recognizer.state == UIGestureRecognizerStateCancelled ||
      recognizer.state == UIGestureRecognizerStateFailed)
    {
      multi_touch_active = FALSE;
      return;
    }
  if (recognizer.state != UIGestureRecognizerStateChanged)
    return;

  ratio = recognizer.scale;
  [recognizer setScale:1.0];
  if (ratio <= 0)
    return;

  /* Convert the incremental pinch ratio to a scroll delta tagged with
   * GDK_CONTROL_MASK so GTK widgets treat it as zoom rather than pan. */
  dy = -log (ratio) * 150.0;
  if (fabs (dy) < 0.01)
    return;

  _gdk_ios_events_deliver_motion (centroid.x, centroid.y);
  _gdk_ios_events_deliver_scroll (0, dy, FALSE, TRUE);
}

- (void)touchesBegan:(NSSet<UITouch *> *)touches withEvent:(UIEvent *)event
{
  UITouch *touch = [touches anyObject];
  CGPoint p = [touch locationInView:self];
  guint button;

  if (touch.type == UITouchTypeIndirectPointer)
    {
      button = (event.buttonMask & UIEventButtonMaskSecondary) ? 3 : 1;
      _gdk_ios_events_deliver_motion (p.x, p.y);
      _gdk_ios_events_deliver_button (GDK_BUTTON_PRESS, button, p.x, p.y);
      return;
    }

  if (live_touch_count (event) >= 2)
    {
      multi_touch_active = TRUE;
      if (touch1_down)
        {
          _gdk_ios_events_deliver_button (GDK_BUTTON_RELEASE, 1, p.x, p.y);
          touch1_down = FALSE;
        }
      return;
    }

  if (multi_touch_active)
    return;

  _gdk_ios_events_deliver_motion (p.x, p.y);
  _gdk_ios_events_deliver_button (GDK_BUTTON_PRESS, 1, p.x, p.y);
  touch1_down = TRUE;
}

- (void)touchesMoved:(NSSet<UITouch *> *)touches withEvent:(UIEvent *)event
{
  UITouch *touch = [touches anyObject];
  CGPoint p = [touch locationInView:self];

  if (touch.type != UITouchTypeIndirectPointer &&
      (multi_touch_active || !touch1_down))
    return;

  _gdk_ios_events_deliver_motion (p.x, p.y);
}

- (void)touchesEnded:(NSSet<UITouch *> *)touches withEvent:(UIEvent *)event
{
  UITouch *touch = [touches anyObject];
  CGPoint p = [touch locationInView:self];
  guint button;

  if (touch.type == UITouchTypeIndirectPointer)
    {
      button = (event.buttonMask & UIEventButtonMaskSecondary) ? 3 : 1;
      _gdk_ios_events_deliver_button (GDK_BUTTON_RELEASE, button, p.x, p.y);
      return;
    }

  if (live_touch_count (event) == 0)
    {
      if (touch1_down)
        {
          _gdk_ios_events_deliver_button (GDK_BUTTON_RELEASE, 1, p.x, p.y);
          touch1_down = FALSE;
        }
      multi_touch_active = FALSE;
    }
}

- (void)touchesCancelled:(NSSet<UITouch *> *)touches withEvent:(UIEvent *)event
{
  [self touchesEnded:touches withEvent:event];
}

- (void)pressesBegan:(NSSet<UIPress *> *)presses withEvent:(UIPressesEvent *)event
{
  BOOL handled = NO;

  for (UIPress *press in presses)
    {
      if (press.key != nil)
        {
          guint keycode = (guint) press.key.keyCode;
          guint keyval = _gdk_ios_keysyms_get_keyval (press.key);
          GdkModifierType state = _gdk_ios_keysyms_get_modifiers (press.key.modifierFlags);

          _gdk_ios_events_set_modifiers (state);
          _gdk_ios_events_deliver_key (GDK_KEY_PRESS, keycode, keyval, state);
          handled = YES;
        }
    }

  if (!handled)
    [super pressesBegan:presses withEvent:event];
}

- (void)pressesEnded:(NSSet<UIPress *> *)presses withEvent:(UIPressesEvent *)event
{
  BOOL handled = NO;

  for (UIPress *press in presses)
    {
      if (press.key != nil)
        {
          guint keycode = (guint) press.key.keyCode;
          guint keyval = _gdk_ios_keysyms_get_keyval (press.key);
          GdkModifierType state = _gdk_ios_keysyms_get_modifiers (press.key.modifierFlags);

          _gdk_ios_events_set_modifiers (state);
          _gdk_ios_events_deliver_key (GDK_KEY_RELEASE, keycode, keyval, state);
          handled = YES;
        }
    }

  if (!handled)
    [super pressesEnded:presses withEvent:event];
}

@end
