/*--------------------------------------------------------------------
 *    The MB-system:  mbvq_rhi_view.h  1/2/2027
 *
 *    Copyright (c) 2027 by
 *    Christian dos Santos Ferreira
 *      MARUM
 *      University of Bremen
 *      Bremen Germany
 *    David W. Caress (caress@mbari.org)
 *      Monterey Bay Aquarium Research Institute
 *      Moss Landing, California, USA
 *    Dale N. Chayes
 *      Center for Coastal and Ocean Mapping
 *      University of New Hampshire
 *      Durham, New Hampshire, USA
 *
 *    MB-System was created by Caress and Chayes in 1992 at the
 *      Lamont-Doherty Earth Observatory
 *      Columbia University
 *      Palisades, NY 10964
 *
 *    See README.md file for copying and redistribution conditions.
 *--------------------------------------------------------------------*/
/*
 * The base of the QRhi views of mbview-qt and mbwcdview (library mbrenderer):
 * the message over a view that cannot be drawn, and whether the view has a
 * picture to draw into.
 *
 * A QRhiWidget draws into a texture of its own, its picture here, which Qt
 * then puts into the window. Where the graphics card has no memory for the
 * picture, or for the depth-stencil buffer or the render target that go with
 * it, the view would stay empty, as Qt tells it nothing (6.8 to 6.12):
 * - On Metal the picture counts as made, and render() draws into nothing. It
 *   is not made again while the view keeps its size, and the QRhi, which
 *   never takes it off its list, writes into it at its own end, when it is
 *   deleted already.
 * - On Direct3D and Vulkan Qt only writes a warning. A new view gets no call
 *   of initialize() and render(). One that changed its size gets them with
 *   the render target of the picture before, which Qt makes again around the
 *   missing picture when it is used or asked for its size. On Vulkan that
 *   can end the program.
 * - On OpenGL only the render target fails. Qt gives a new view no call of
 *   initialize() and render() then, but after a change of size it makes the
 *   render target in the pass without a look at the result, and the view
 *   shows what was in the memory.
 */

#ifndef MBVQ_RHI_VIEW_H
#define MBVQ_RHI_VIEW_H

#include <QRhiWidget>

class QLabel;

namespace mbvq {

class RhiViewBase : public QRhiWidget {
 public:
  explicit RhiViewBase(QWidget *parent) : QRhiWidget(parent) {}
  /* for tests: the picture of the next frame counts as one that got no
     memory */
  void fail_next_picture() { fail_picture_ = true; }

 protected:
  void paintEvent(QPaintEvent *event) override;
  void resizeEvent(QResizeEvent *event) override;

  /* First in render(): whether the view has a picture to draw into. Where it
     has none, picture_failed() was called, and render() draws nothing. The
     next paint makes the picture again. initialize() runs before this and
     takes the size from colorTexture(), not from the render target. */
  bool begin_render();
  /* the view has no picture: it says so with show_message() */
  virtual void picture_failed() = 0;

  /* The message, which covers the view until hide_message(), to be called
     where a frame is drawn. It takes the mouse, so that nothing below it is
     picked or edited unseen. A click on it draws the view again, from
     initialize() on; where there was not enough graphics memory (no_memory) it
     asks for that click. */
  void show_message(const QString &text, bool no_memory);
  void hide_message();
  bool message_shown() const;

 private:
  void drop_picture();

  QLabel *message_ = nullptr; /* made by the first show_message() */
  int renders_ = 0;           /* calls of begin_render() */
  QSize picture_size_;        /* the picture's, when begin_render() last passed */
  bool fail_picture_ = false;
};

}  // namespace mbvq

#endif
