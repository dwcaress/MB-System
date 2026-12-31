/*--------------------------------------------------------------------
 *    The MB-system:  mbvq_scale.cc  12/31/2026
 *
 *    Copyright (c) 2026 by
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
 * The colour scale over the map view (see mbvq_scale.h).
 */

#include "mbvq_scale.h"

#include "mbvq_axes.h"

#include <QColor>
#include <QFont>
#include <QFontMetricsF>
#include <QPainter>
#include <QPen>
#include <QPointF>
#include <QPolygonF>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <iterator>

namespace mbvq {

namespace {

/* logical pixels: the panel's distance from the view's edges */
constexpr double kMargin = 8.0;
/* the length of the bar at 100 percent, as a part of the view's height
   (upright) or width (lying) within limits */
struct BarLength {
  double part, shortest, longest;
};
constexpr BarLength kUpright = {0.45, 110.0, 230.0};
constexpr BarLength kLying = {0.35, 150.0, 250.0};
/* the height of the texts at 100 percent, and the smallest one */
constexpr double kText = 11.0;
constexpr double kSmallestText = 8.0;

/* The measures of a scale of a size, in logical pixels; the numbers are those
   at 100 percent. */
struct Measures {
  explicit Measures(int percent) : size(percent / 100.0), letters(std::max(size, kSmallestText / kText)) {}
  double size;
  double letters; /* of the texts and the room for them */
  /* the panel's padding and the radius of its corners */
  double padding = 8.0 * size;
  double round = 5.0 * size;
  /* the width of the bar, the marks beside it, and their distance to the
     texts */
  double bar_width = 13.0 * size;
  double mark = 4.0 * size;
  double mark_gap = 3.0 * letters;
  /* the room between the texts over the bar and the bar: with an upright one
     the value at its upper end reaches into it */
  double head_gap = 7.0 * letters;
  double head_gap_lying = 5.0 * letters;
  /* the tip at an end of the bar, for the values beyond it */
  double tip = 9.0 * size;
  /* the height of the texts, the longest name written whole over an upright
     bar, the distance of the values beside it (about; at least a line and
     line_gap), and the room between texts side by side and beyond the outer
     ones */
  int text = static_cast<int>(std::lround(kText * letters));
  double name_width = 170.0 * letters;
  double tick_distance = 34.0 * letters;
  double line_gap = 2.0 * letters;
  double text_gap = 7.0 * letters;
  double edge_gap = 4.0 * letters;
};

QFont text_font(int pixels, bool bold) {
  QFont font;
  font.setPixelSize(pixels);
  font.setWeight(bold ? QFont::DemiBold : QFont::Normal);
  /* the picture is blended over the map: no coloured fringes */
  font.setStyleStrategy(QFont::NoSubpixelAntialias);
  return font;
}

/* 1, 2 or 5 times a power of ten, the next one from step on */
double round_step(double step) {
  const double power = std::pow(10.0, std::floor(std::log10(step)));
  for (const double factor : {1.0, 2.0, 5.0})
    if (step <= factor * power * (1.0 + 1.0e-9))
      return factor * power;
  return 10.0 * power;
}

/* the decimals that multiples of a step (round_step()) need */
int decimals_of(double step) { return std::max(0, -static_cast<int>(std::floor(std::log10(step) + 1.0e-9))); }

/* a value to those decimals, without zeros behind the last digit */
QString number(double value, double step) {
  const int decimals = decimals_of(step);
  if (decimals > 6 || std::fabs(value) >= 1.0e7)
    return QString::number(value, 'g', 4);
  QString text = QString::number(value, 'f', decimals);
  if (text.contains(QLatin1Char('.'))) {
    while (text.endsWith(QLatin1Char('0')))
      text.chop(1);
    if (text.endsWith(QLatin1Char('.')))
      text.chop(1);
  }
  return text == QStringLiteral("-0") ? QStringLiteral("0") : text;
}

/* the value at a place of the bar (0 to 1), and the place of a value */
double value_at(const struct mbvq_scale &scale, double place) {
  const double at = std::clamp(place, 0.0, 1.0) * MBVQ_SCALE_STEPS;
  const int k = std::min(static_cast<int>(at), MBVQ_SCALE_STEPS - 1);
  return scale.value[k] + (at - k) * (scale.value[k + 1] - scale.value[k]);
}

double place_of(const struct mbvq_scale &scale, double value) {
  const double *const end = scale.value + MBVQ_SCALE_STEPS;
  const double *const above = std::clamp(std::upper_bound(scale.value, end, value), scale.value + 1, end);
  const double step = above[0] - above[-1];
  const double part = step > 0.0 ? std::clamp((value - above[-1]) / step, 0.0, 1.0) : 0.0;
  return (static_cast<double>(above - 1 - scale.value) + part) / MBVQ_SCALE_STEPS;
}

/* The values beside a bar with room for about intervals of them, at least
   gap (of the bar's length) apart: its ends; between them, without
   equalization, the multiples of a round step; with it values near equal
   distances along the bar, each rounded as the values around it allow, but
   not finer than the ends. No text comes twice. */
std::vector<ScaleTick> make_ticks(const struct mbvq_scale &scale, int intervals, double gap) {
  const double lowest = scale.value[0], highest = scale.value[MBVQ_SCALE_STEPS];
  const double fine = round_step((highest - lowest) / 200.0);
  std::vector<ScaleTick> ticks{{0.0, number(lowest, fine)}, {1.0, number(highest, fine)}};
  double last = 0.0;
  const auto add = [&](double value, double step) {
    const double place = place_of(scale, value);
    const QString text = number(value, step);
    if (place >= last + gap && place <= 1.0 - gap && text != ticks.back().text && text != ticks[0].text && text != ticks[1].text) {
      ticks.push_back({place, text});
      last = place;
    }
  };
  if (!scale.equalized) {
    const double step = round_step((highest - lowest) / intervals);
    for (double k = std::ceil(lowest / step); k * step <= highest; k++)
      add(k * step, step);
    return ticks;
  }
  const double finest = std::pow(10.0, -decimals_of(fine));
  for (int i = 1; i < intervals; i++) {
    const double around = value_at(scale, (i + 0.5) / intervals) - value_at(scale, (i - 0.5) / intervals);
    if (!(around > 0.0))
      continue;
    const double step = std::max(round_step(around / 5.0), finest);
    add(std::round(value_at(scale, static_cast<double>(i) / intervals) / step) * step, step);
  }
  return ticks;
}

/* The values under a lying bar of a length: as many as have room beside each
   other, which depends on how many digits their step needs. */
std::vector<ScaleTick> make_ticks_lying(const struct mbvq_scale &scale, double length, const Measures &m, const QFontMetricsF &font) {
  for (int intervals = static_cast<int>(length / m.tick_distance);;) {
    double widest = 0.0;
    for (const ScaleTick &tick : make_ticks(scale, intervals, 0.0))
      widest = std::max(widest, font.horizontalAdvance(tick.text));
    const double each = (widest + m.text_gap) / length;
    const int fit = std::max(1, static_cast<int>(1.0 / each));
    if (fit >= intervals)
      return make_ticks(scale, intervals, each);
    intervals = fit;
  }
}

bool same(const struct mbvq_scale &a, const struct mbvq_scale &b) {
  return a.equalized == b.equalized && a.below == b.below && a.above == b.above && std::strcmp(a.label, b.label) == 0 &&
         std::equal(std::begin(a.value), std::end(a.value), std::begin(b.value)) &&
         std::memcmp(a.color, b.color, sizeof(a.color)) == 0 &&
         std::memcmp(a.below_color, b.below_color, sizeof(a.below_color)) == 0 &&
         std::memcmp(a.above_color, b.above_color, sizeof(a.above_color)) == 0;
}

QColor color_of(const unsigned char rgb[3]) { return QColor(rgb[0], rgb[1], rgb[2]); }

/* the length of the bar in a view, whose panel takes rest more along it: no
   more than there is room for, but not below the shortest one */
double bar_length(QSizeF view, bool horizontal, double size, double rest) {
  const BarLength &bar = horizontal ? kLying : kUpright;
  const double extent = horizontal ? view.width() : view.height();
  const double length = std::round(size * std::clamp(bar.part * extent, bar.shortest, bar.longest));
  const double room = std::floor(extent - 2.0 * kMargin - rest);
  return std::max(std::min(length, room), std::min(size, 1.0) * bar.shortest);
}

/* whether a view has room for a panel: an upright one takes no more than half
   of its width, a lying one of its height */
bool has_room(QSizeF view, QSizeF panel, bool horizontal) {
  return panel.width() + 2.0 * kMargin <= (horizontal ? 1.0 : 0.5) * view.width() &&
         panel.height() + 2.0 * kMargin <= (horizontal ? 0.5 : 1.0) * view.height();
}

/* scale_layout() for one size, percent; false if the view has no room for it */
bool layout_of_size(const struct mbvq_scale &scale, QSizeF view, bool horizontal, int percent, ScaleLayout *layout) {
  const Measures m(percent);
  const QFontMetricsF bold(text_font(m.text, true)), plain(text_font(m.text, false));
  const double line = std::ceil(plain.height());
  *layout = ScaleLayout();
  layout->horizontal = horizontal;
  layout->percent = percent;
  layout->title_baseline = m.padding + bold.ascent();
  if (scale.equalized)
    layout->note = QStringLiteral("equalized");
  if (horizontal) {
    /* the values at the ends reach beyond them, or the tips */
    const std::vector<ScaleTick> ends = make_ticks(scale, 1, 1.0);
    const auto beyond = [&plain, &m](const QString &text, bool tip) {
      return std::ceil(std::max(m.padding + (tip ? m.tip : 0.0), 0.5 * plain.horizontalAdvance(text) + m.edge_gap));
    };
    const double left = beyond(ends[0].text, scale.below), right = beyond(ends[1].text, scale.above);
    const double length = bar_length(view, true, m.size, left + right);
    /* the name and the note over the bar's two ends, the values under it */
    const double note = scale.equalized ? plain.horizontalAdvance(layout->note) : 0.0;
    layout->title = bold.elidedText(QString::fromUtf8(scale.label), Qt::ElideRight, scale.equalized ? length - note - m.text_gap : length);
    layout->ticks = make_ticks_lying(scale, length, m, plain);
    layout->bar = QRectF(left, m.padding + line + m.head_gap_lying, length, m.bar_width);
    layout->note_left = layout->bar.right() - note;
    layout->note_baseline = m.padding + plain.ascent();
    layout->panel = QSizeF(left + length + right,
                           std::ceil(layout->bar.bottom() + m.mark + m.mark_gap + plain.capHeight() + m.padding));
    return has_room(view, layout->panel, true);
  }
  const double head = line * (scale.equalized ? 2.0 : 1.0) + m.head_gap + (scale.above ? m.tip : 0.0);
  /* the value at the bar's lower end reaches below it, or the tip */
  const double rest = head + 2.0 * m.padding + (scale.below ? m.tip : m.line_gap);
  const double length = bar_length(view, false, m.size, rest);
  layout->title = bold.elidedText(QString::fromUtf8(scale.label), Qt::ElideRight, m.name_width);
  layout->ticks = make_ticks(scale, static_cast<int>(length / m.tick_distance), (line + m.line_gap) / length);

  double text = 0.0;
  for (const ScaleTick &tick : layout->ticks)
    text = std::max(text, plain.horizontalAdvance(tick.text));
  const double inner = std::ceil(std::max({m.bar_width + m.mark + m.mark_gap + text, bold.horizontalAdvance(layout->title),
                                           plain.horizontalAdvance(layout->note)}));
  layout->note_left = m.padding;
  layout->note_baseline = m.padding + line + plain.ascent();
  layout->bar = QRectF(m.padding, m.padding + head, m.bar_width, length);
  layout->panel = QSizeF(inner + 2.0 * m.padding, length + rest);
  return has_room(view, layout->panel, false);
}

}  // namespace

bool scale_layout(const struct mbvq_scale &scale, QSizeF view, const ScalePlace &place, ScaleLayout *layout) {
  for (auto percent = std::rbegin(kScaleSizes); percent != std::rend(kScaleSizes); ++percent)
    if (*percent <= place.percent && layout_of_size(scale, view, place.horizontal, *percent, layout))
      return true;
  return false;
}

/* the picture of a scale laid out */
static QImage paint_scale(const struct mbvq_scale &scale, const ScaleLayout &layout, double ratio, bool bottom_up) {
  const bool horizontal = layout.horizontal;
  const Measures m(layout.percent);
  QImage painted(static_cast<int>(std::ceil(ratio * layout.panel.width())),
                 static_cast<int>(std::ceil(ratio * layout.panel.height())), QImage::Format_ARGB32_Premultiplied);
  if (painted.isNull())
    return QImage();
  painted.fill(Qt::transparent);
  QPainter painter(&painted);
  painter.setRenderHint(QPainter::Antialiasing);
  painter.setPen(Qt::NoPen);
  painter.setBrush(QColor(255, 255, 255, 205));
  painter.save();
  painter.scale(ratio, ratio);
  painter.drawRoundedRect(QRectF(QPointF(0.0, 0.0), layout.panel), m.round, m.round);
  painter.restore();

  /* the bar, its frame and the marks in whole physical pixels: a row (lying:
     a column) of the bar shows the step in its middle */
  const int thin = std::max(1, static_cast<int>(std::lround(ratio * m.size)));
  const QRect bar(static_cast<int>(std::lround(ratio * layout.bar.left())), static_cast<int>(std::lround(ratio * layout.bar.top())),
                  static_cast<int>(std::lround(ratio * layout.bar.width())),
                  static_cast<int>(std::lround(ratio * layout.bar.height())));
  const QColor ink(25, 25, 25);
  painter.fillRect(bar.adjusted(-thin, -thin, thin, thin), ink);
  const int length = horizontal ? bar.width() : bar.height();
  for (int i = 0; i < length; i++) {
    /* from the lower end, which is the left one of a lying bar */
    const QColor color = color_of(scale.color[static_cast<int>((i + 0.5) * MBVQ_SCALE_STEPS / length)]);
    if (horizontal)
      painter.fillRect(bar.left() + i, bar.top(), 1, bar.height(), color);
    else
      painter.fillRect(bar.left(), bar.bottom() - i, bar.width(), 1, color);
  }
  /* the place of a value along the bar, its lower end at 0 */
  const auto along = [&bar, horizontal](double place) {
    return horizontal ? bar.left() + bar.width() * place : bar.top() + bar.height() * (1.0 - place);
  };
  /* the tips, from the middle of the frame's line at that end */
  painter.setPen(QPen(ink, thin, Qt::SolidLine, Qt::SquareCap, Qt::MiterJoin));
  const auto tip = [&](double end, double direction, const unsigned char rgb[3]) {
    const double base = end + 0.5 * thin * direction, point = base + ratio * (m.tip - m.size) * direction;
    const double from = (horizontal ? bar.top() : bar.left()) - 0.5 * thin;
    const double to = from + (horizontal ? bar.height() : bar.width()) + thin;
    QPolygonF corners({QPointF(from, base), QPointF(0.5 * (from + to), point), QPointF(to, base)});
    if (horizontal)
      for (QPointF &corner : corners)
        corner = corner.transposed();
    painter.setBrush(color_of(rgb));
    painter.drawPolygon(corners);
  };
  if (scale.above)
    tip(along(1.0), horizontal ? 1.0 : -1.0, scale.above_color);
  if (scale.below)
    tip(along(0.0), horizontal ? -1.0 : 1.0, scale.below_color);
  const int mark = static_cast<int>(std::lround(ratio * m.mark));
  for (const ScaleTick &tick : layout.ticks) {
    const int at = static_cast<int>(std::lround(along(tick.place) - 0.5 * thin));
    if (horizontal)
      painter.fillRect(at, bar.bottom() + 1, thin, mark, ink);
    else
      painter.fillRect(bar.right() + 1, at, mark, thin, ink);
  }

  painter.scale(ratio, ratio);
  painter.setPen(ink);
  painter.setFont(text_font(m.text, true));
  painter.drawText(QPointF(layout.bar.left(), layout.title_baseline), layout.title);
  painter.setFont(text_font(m.text, false));
  if (!layout.note.isEmpty())
    painter.drawText(QPointF(layout.note_left, layout.note_baseline), layout.note);
  const QFontMetricsF font(text_font(m.text, false));
  for (const ScaleTick &tick : layout.ticks) {
    const double at = along(tick.place) / ratio;
    if (horizontal)
      painter.drawText(QPointF(at - 0.5 * font.horizontalAdvance(tick.text), layout.bar.bottom() + m.mark + m.mark_gap + font.capHeight()),
                       tick.text);
    else
      painter.drawText(QPointF(layout.bar.right() + m.mark + m.mark_gap, at + 0.5 * font.capHeight()), tick.text);
  }
  painter.end();
  return texture_picture(painted, ratio, bottom_up);
}

QImage scale_picture(const struct mbvq_scale &scale, QSize pixels, double ratio, const ScalePlace &place, bool bottom_up) {
  ScaleLayout layout;
  if (!(ratio > 0.0) || !scale_layout(scale, QSizeF(pixels) / ratio, place, &layout))
    return QImage();
  return paint_scale(scale, layout, ratio, bottom_up);
}

QRect scale_rect(QSize pixels, QSize picture, double ratio, const ScalePlace &place, bool axes) {
  const int margin = static_cast<int>(std::lround(kMargin * ratio));
  const QRect room = QRect(QPoint(0, 0), pixels).adjusted(margin, margin, -margin, -margin);
  QRect at(room.topLeft(), picture);
  if (place.corner == ScaleCorner::UpperRight || place.corner == ScaleCorner::LowerRight)
    at.moveRight(room.right());
  if (place.corner == ScaleCorner::LowerLeft || place.corner == ScaleCorner::LowerRight)
    at.moveBottom(room.bottom());
  const QRect taken = axes ? axes_rect(pixels, ratio) : QRect();
  if (at.intersects(taken)) {
    QRect above = at, beside = at;
    above.moveBottom(taken.top() - margin);
    beside.moveLeft(taken.right() + margin);
    at = place.horizontal ? beside : above;
    if (!room.contains(at))
      at = place.horizontal ? above : beside;
  }
  return room.contains(at) ? at : QRect();
}

QImage ScalePainter::picture(QSize pixels, double ratio, bool bottom_up) {
  struct mbvq_scale now;
  if (!shown_ || !(ratio > 0.0) || !source_ || !source_(&now))
    return QImage();
  const QSizeF view = QSizeF(pixels) / ratio;
  const bool kept = valid_ && ratio == ratio_ && bottom_up == bottom_up_ && same(now, scale_);
  if (!kept || view != view_) {
    if (!kept)
      picture_ = QImage();
    ScaleLayout layout;
    fits_ = scale_layout(now, view, place_, &layout);
    /* the size of a view changes only the length of the bar, which grows no
       further in a large one, and seldom the scale's own size: a window that is
       resized mostly keeps its picture */
    if (fits_ && (picture_.isNull() || layout.percent != layout_.percent || layout.bar != layout_.bar)) {
      picture_ = paint_scale(now, layout, ratio, bottom_up);
      layout_ = layout;
      pictures_++;
    }
    view_ = view;
    scale_ = now;
    ratio_ = ratio;
    bottom_up_ = bottom_up;
    valid_ = true;
  }
  return fits_ ? picture_ : QImage();
}

void ScalePainter::set_place(const ScalePlace &place) {
  if (place.horizontal != place_.horizontal || place.percent != place_.percent)
    valid_ = false;
  place_ = place;
}

}  // namespace mbvq
