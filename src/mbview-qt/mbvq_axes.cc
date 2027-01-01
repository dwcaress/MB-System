/*--------------------------------------------------------------------
 *    The MB-system:  mbvq_axes.cc  12/14/2026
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

#include "mbvq_axes.h"

#include "mbvq.h"

#include <QColor>
#include <QFont>
#include <QFontMetricsF>
#include <QLinearGradient>
#include <QPainter>
#include <QPainterPath>
#include <QPen>
#include <QPointF>
#include <QPolygonF>
#include <QRadialGradient>
#include <QString>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <iterator>
#include <utility>
#include <vector>

namespace mbvq {

namespace {

/* the picture's side and its distance from the edges of the view, logical
   pixels */
constexpr int kSide = 104;
constexpr int kMargin = 4;
/* the triad: an arrow from the centre to its tip, logical pixels, and its
   parts as fractions of that length */
constexpr double kLength = 36.0;
constexpr double kShaftRadius = 0.055;
constexpr double kConeRadius = 0.14;
constexpr double kConeLength = 0.32;
constexpr double kBallRadius = 0.1;
/* the distance of two letters side by side, centre to centre, logical
   pixels */
constexpr double kLetterGap = 12.0;
/* the points on a circle of a shaft or cone */
constexpr int kCirclePoints = 24;
constexpr double kPi = 3.14159265358979323846;
/* the move of an arrow's tip, physical pixels, from which a picture is made
   again (AxesPainter::picture()) */
constexpr double kVisibleMove = 0.25;

/* whether the axes are shown in new views (set_axes_default()) */
bool axes_shown_default = false;

/* whether the picture of a at ratio differs visibly from that of b
   (axes_still()) */
bool moved(const struct mbvq_axes &a, const struct mbvq_axes &b, double ratio) {
  if (a.display_3d != b.display_3d)
    return true;
  double change = std::max(std::fabs(a.across - b.across), std::fabs(a.upward - b.upward));
  for (int i = 0; i < 3; i++)
    change = std::max(change, std::max(std::fabs(a.east[i] - b.east[i]),
                                       std::max(std::fabs(a.north[i] - b.north[i]), std::fabs(a.up[i] - b.up[i]))));
  return change >= std::min(axes_still(a, ratio), axes_still(b, ratio));
}

struct Vector {
  double x, y, z;
};

Vector operator+(const Vector &a, const Vector &b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }

Vector operator*(double s, const Vector &a) { return {s * a.x, s * a.y, s * a.z}; }

Vector cross(const Vector &a, const Vector &b) {
  return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}

Vector unit(const Vector &a) {
  const double length = std::sqrt(a.x * a.x + a.y * a.y + a.z * a.z);
  return length > 0.0 ? (1.0 / length) * a : a;
}

/* An axis as the triad shows it, from v, its unit eye direction: a step of
   one arrow along the axis as the view draws the scene (as the 3D soundings
   view draws the edges of its box), stretched across and up the screen as
   the view stretches its picture, towards or away from the viewer as it is.
   So an arrow is as much shorter than kLength on the screen as a step along
   its axis is in the view: tilted towards or away from the viewer, down to
   its tip seen end on, or along the direction in which the view squeezes
   its picture. Not a unit vector: it is at least the smaller pixel scale
   long, and the arrow's shaft and cone keep their width (draw_arrow()). */
Vector shown(const struct mbvq_axes &axes, const double v[3]) {
  return {axes.across * v[0], axes.upward * v[1], v[2]};
}

/* eye coordinates, one arrow long, in the overlay's pixels, y down */
class Screen {
 public:
  Screen(QPointF centre, double length) : centre_(centre), length_(length) {}

  QPointF operator()(const Vector &v) const { return centre_ + QPointF(length_ * v.x, -length_ * v.y); }
  /* the direction of v on the screen, and its length there as a fraction of
     an arrow */
  QPointF direction(const Vector &v, double *fraction) const {
    const QPointF d(v.x, -v.y);
    *fraction = std::hypot(d.x(), d.y());
    return *fraction > 1.0e-6 ? d / *fraction : QPointF(0.0, 0.0);
  }

 private:
  QPointF centre_;
  double length_;
};

/* the convex hull of points (Andrew's monotone chain) */
QPolygonF hull(std::vector<QPointF> points) {
  std::sort(points.begin(), points.end(), [](const QPointF &a, const QPointF &b) {
    return a.x() < b.x() || (a.x() == b.x() && a.y() < b.y());
  });
  const auto turn = [](const QPointF &o, const QPointF &a, const QPointF &b) {
    return (a.x() - o.x()) * (b.y() - o.y()) - (a.y() - o.y()) * (b.x() - o.x());
  };
  std::vector<QPointF> chain(2 * points.size() + 1);
  size_t k = 0;
  for (const QPointF &point : points) {
    while (k >= 2 && turn(chain[k - 2], chain[k - 1], point) <= 0.0)
      k--;
    chain[k++] = point;
  }
  const size_t lower = k + 1;
  for (size_t i = points.size(); i-- > 1;) {
    while (k >= lower && turn(chain[k - 2], chain[k - 1], points[i - 1]) <= 0.0)
      k--;
    chain[k++] = points[i - 1];
  }
  QPolygonF polygon;
  for (size_t i = 0; i + 1 < k; i++)
    polygon << chain[i];
  return polygon;
}

/* a circle of radius r around the axis d (with u and w square to it and to
   each other) at t along it, on the screen */
std::vector<QPointF> circle(const Screen &screen, const Vector &d, const Vector &u, const Vector &w, double t,
                            double r) {
  std::vector<QPointF> points;
  points.reserve(kCirclePoints);
  for (int i = 0; i < kCirclePoints; i++) {
    const double angle = 2.0 * kPi * i / kCirclePoints;
    points.push_back(screen(t * d + (r * std::cos(angle)) * u + (r * std::sin(angle)) * w));
  }
  return points;
}

/* the outline of the ball and the arrows: 0.8 logical pixels in physical
   pixels as the views round their line widths (at least one, rounded up
   only from three quarters), as a cosmetic pen, which QPainter strokes at
   one physical pixel without building a path around the line (a pen of 1.6
   physical pixels took 60 % of a picture's time at ratio 2) */
QPen outline_pen(const QColor &colour, double ratio) {
  QPen pen(colour, std::max(1.0, std::floor(0.8 * ratio + 0.25)));
  pen.setCosmetic(true);
  return pen;
}

/* a shading across a part of an arrow, light towards the upper left */
QLinearGradient shading(QPointF middle, QPointF across, double half_width, const QColor &colour) {
  QPointF dark(-across.y(), across.x());
  if (dark.x() + dark.y() < 0.0)
    dark = -dark;
  if (dark.isNull())
    dark = QPointF(0.7071, 0.7071);
  QLinearGradient gradient(middle - half_width * dark, middle + half_width * dark);
  gradient.setColorAt(0.0, colour.lighter(165));
  gradient.setColorAt(0.45, colour);
  gradient.setColorAt(1.0, colour.darker(190));
  return gradient;
}

/* A part of the pictures that does not turn with the axes, painted once and
   copied into each picture pixel for pixel: the ball at the centre and the
   letters with their halos, whose gradient, text paths and strokes took
   half of a picture's time at ratio 2. Physical pixels, premultiplied
   ARGB32. */
struct Sprite {
  double ratio;
  bool ball;
  QString text;   /* a letter's */
  QRgb colour;    /* a letter's */
  QPointF centre; /* the ball's in the picture */
  QImage image;
  /* a letter: the centre of its box in the image; the ball: the image's
     upper left corner in the picture (a whole pixel) */
  QPointF origin;
};

/* the sprites made so far: five for each pixel ratio of the views */
std::vector<Sprite> &sprites() {
  static std::vector<Sprite> made;
  return made;
}

const Sprite *find_sprite(double ratio, bool ball, const QString &text, QRgb colour, QPointF centre) {
  for (const Sprite &sprite : sprites())
    if (sprite.ratio == ratio && sprite.ball == ball && sprite.text == text && sprite.colour == colour &&
        sprite.centre == centre)
      return &sprite;
  return nullptr;
}

/* keeps a new sprite (forgetting all after many pixel ratios); valid until
   the next one is kept */
const Sprite *keep_sprite(Sprite sprite) {
  std::vector<Sprite> &made = sprites();
  if (made.size() >= 40)
    made.clear();
  made.push_back(std::move(sprite));
  return &made.back();
}

/* copies a sprite into the picture, its upper left corner at a pixel */
void blit(QPainter &painter, QPoint at, const QImage &image) {
  painter.save();
  painter.resetTransform();
  painter.drawImage(at, image);
  painter.restore();
}

/* text centred on a place, in a colour with a light halo, placed to the
   nearest physical pixel */
void draw_label(QPainter &painter, double ratio, QPointF at, const QString &text, const QColor &colour) {
  const Sprite *sprite = find_sprite(ratio, false, text, colour.rgba(), QPointF());
  if (sprite == nullptr) {
    QFont font;
    font.setBold(true);
    font.setPixelSize(12);
    const QRectF box = QFontMetricsF(font).tightBoundingRect(text);
    /* the halo's half width and antialiasing around the letter's box */
    const double margin = 3.0;
    QImage image(static_cast<int>(std::ceil((box.width() + 2.0 * margin) * ratio)),
                 static_cast<int>(std::ceil((box.height() + 2.0 * margin) * ratio)),
                 QImage::Format_ARGB32_Premultiplied);
    if (image.isNull())
      return;
    image.fill(Qt::transparent);
    const QPointF centre(0.5 * image.width(), 0.5 * image.height());
    QPainter letter(&image);
    letter.setRenderHint(QPainter::Antialiasing);
    letter.translate(centre);
    letter.scale(ratio, ratio);
    QPainterPath path;
    path.addText(-box.center(), font, text);
    letter.setPen(QPen(QColor(255, 255, 255, 230), 3.0, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    letter.setBrush(Qt::NoBrush);
    letter.drawPath(path);
    letter.setPen(Qt::NoPen);
    letter.setBrush(colour);
    letter.drawPath(path);
    letter.end();
    sprite = keep_sprite({ratio, false, text, colour.rgba(), QPointF(), image, centre});
  }
  blit(painter,
       QPoint(static_cast<int>(std::lround(ratio * at.x() - sprite->origin.x())),
              static_cast<int>(std::lround(ratio * at.y() - sprite->origin.y()))),
       sprite->image);
}

/* the ball at the centre of the triad, light towards the upper left */
void draw_ball(QPainter &painter, double ratio, QPointF centre) {
  const QPointF at = ratio * centre;
  const Sprite *sprite = find_sprite(ratio, true, QString(), 0, at);
  if (sprite == nullptr) {
    const double radius = kLength * kBallRadius;
    /* the ball, half its outline and antialiasing, in physical pixels */
    const double extent = ratio * (radius + 1.5);
    const int left = static_cast<int>(std::floor(at.x() - extent));
    const int top = static_cast<int>(std::floor(at.y() - extent));
    QImage image(static_cast<int>(std::ceil(at.x() + extent)) - left,
                 static_cast<int>(std::ceil(at.y() + extent)) - top, QImage::Format_ARGB32_Premultiplied);
    if (image.isNull())
      return;
    image.fill(Qt::transparent);
    /* painted where it is in the picture, with the image's corner moved to
       the picture's */
    QPainter ball(&image);
    ball.setRenderHint(QPainter::Antialiasing);
    ball.translate(-left, -top);
    ball.scale(ratio, ratio);
    QRadialGradient gradient(centre - QPointF(0.35 * radius, 0.35 * radius), 1.6 * radius);
    gradient.setColorAt(0.0, QColor(235, 235, 235));
    gradient.setColorAt(1.0, QColor(95, 95, 95));
    ball.setPen(outline_pen(QColor(60, 60, 60), ratio));
    ball.setBrush(gradient);
    ball.drawEllipse(centre, radius, radius);
    ball.end();
    sprite = keep_sprite({ratio, true, QString(), 0, at, image, QPointF(left, top)});
  }
  blit(painter, sprite->origin.toPoint(), sprite->image);
}

struct Axis {
  Vector direction;
  QColor colour;
  const char *label;
};

/* one arrow: a shaft and a cone, drawn far to near, as long as its
   direction d (shown()), their circles square to d and as wide as in an
   arrow of kLength */
void draw_arrow(QPainter &painter, double ratio, const Screen &screen, const Axis &axis) {
  const Vector d = axis.direction;
  const Vector n = unit(d);
  const Vector reference = std::fabs(n.z) < 0.9 ? Vector{0.0, 0.0, 1.0} : Vector{1.0, 0.0, 0.0};
  const Vector u = unit(cross(n, reference));
  const Vector w = cross(n, u);
  const double base = 1.0 - kConeLength;
  double fraction = 0.0;
  const QPointF along = screen.direction(d, &fraction);
  const QPen outline = outline_pen(axis.colour.darker(230), ratio);

  std::vector<QPointF> shaft_points = circle(screen, d, u, w, 0.0, kShaftRadius);
  const std::vector<QPointF> shaft_end = circle(screen, d, u, w, base, kShaftRadius);
  shaft_points.insert(shaft_points.end(), shaft_end.begin(), shaft_end.end());
  const QPolygonF shaft = hull(shaft_points);
  const QLinearGradient shaft_shading =
      shading(screen(0.5 * base * d), along, kLength * kShaftRadius, axis.colour);

  const std::vector<QPointF> rim = circle(screen, d, u, w, base, kConeRadius);
  std::vector<QPointF> cone_points = rim;
  cone_points.push_back(screen(d));
  const QPolygonF cone = hull(cone_points);
  const QLinearGradient cone_shading =
      shading(screen((base + kConeLength / 3.0) * d), along, kLength * kConeRadius, axis.colour);

  const auto fill = [&painter, &outline](const QPolygonF &polygon, const QBrush &brush) {
    painter.setPen(outline);
    painter.setBrush(brush);
    painter.drawPolygon(polygon);
  };
  if (d.z < 0.0) {
    /* pointing away: the cone is farthest, its base faces the viewer, the
       shaft is nearest */
    fill(cone, cone_shading);
    QPolygonF disc;
    for (const QPointF &point : rim)
      disc << point;
    fill(disc, axis.colour.darker(135));
    fill(shaft, shaft_shading);
  }
  else {
    fill(shaft, shaft_shading);
    fill(cone, cone_shading);
  }
}

/* Two letters at a and b, b that of the nearer arrow, moved apart across
   direction (the sum of their arrows' directions on the screen): kLetterGap
   apart where they were within half of that, less as they were farther
   apart, unmoved from kLetterGap on; b to the right of the direction unless
   it is already to the left. */
void separate(QPointF &a, QPointF &b, QPointF direction) {
  const QPointF apart = b - a;
  const double distance = std::hypot(apart.x(), apart.y());
  if (distance >= kLetterGap)
    return;
  QPointF side(-direction.y(), direction.x());
  const double length = std::hypot(side.x(), side.y());
  side = length > 1.0e-6 ? side / length : QPointF(1.0, 0.0);
  const double across = apart.x() * side.x() + apart.y() * side.y();
  const double sign = across <= -0.5 ? -1.0 : 1.0;
  const double weight = std::min(1.0, 2.0 * (kLetterGap - distance) / kLetterGap);
  const QPointF push = (0.5 * sign * std::max(0.0, kLetterGap - std::fabs(across)) * weight) * side;
  a -= push;
  b += push;
}

void draw_triad(QPainter &painter, double ratio, const struct mbvq_axes &axes, QPointF centre) {
  const Screen screen(centre, kLength);
  Axis triad[3] = {{shown(axes, axes.east), QColor(214, 39, 40), "X"},
                   {shown(axes, axes.north), QColor(44, 160, 44), "Y"},
                   {shown(axes, axes.up), QColor(31, 90, 210), "Z"}};
  /* far to near: arrows pointing away behind the ball at the centre, those
     pointing towards the viewer in front of it */
  std::sort(std::begin(triad), std::end(triad),
            [](const Axis &a, const Axis &b) { return a.direction.z < b.direction.z; });
  bool ball_drawn = false;
  for (const Axis &axis : triad) {
    if (!ball_drawn && axis.direction.z >= 0.0) {
      draw_ball(painter, ratio, centre);
      ball_drawn = true;
    }
    draw_arrow(painter, ratio, screen, axis);
  }
  if (!ball_drawn)
    draw_ball(painter, ratio, centre);

  /* the letters beyond the tips, beside a tip that points along the line of
     sight, and apart where two arrows point the same way on the screen (a
     view due north shows Y and Z upwards, one over the other) */
  QPointF at[3];
  QPointF along[3];
  for (int i = 0; i < 3; i++) {
    double fraction = 0.0;
    along[i] = screen.direction(triad[i].direction, &fraction);
    const QPointF tip = screen(triad[i].direction);
    at[i] = fraction > 0.3 ? tip + 10.0 * along[i] : tip + QPointF(9.0, -9.0);
  }
  for (int i = 0; i < 3; i++)
    for (int j = i + 1; j < 3; j++)
      separate(at[i], at[j], along[i] + along[j]);
  for (int i = 0; i < 3; i++)
    draw_label(painter, ratio, at[i], QString::fromLatin1(triad[i].label), triad[i].colour.darker(125));
}

/* a north arrow, its left half dark and its right half light */
void draw_north(QPainter &painter, double ratio, const struct mbvq_axes &axes, QPointF centre) {
  QPointF n(axes.across * axes.north[0], -axes.upward * axes.north[1]);
  const double length = std::hypot(n.x(), n.y());
  if (!(length > 1.0e-6))
    return;
  n /= length;
  const QPointF p(-n.y(), n.x());
  const QPointF c = centre - 5.0 * n;
  const QPointF tip = c + 24.0 * n;
  const QPointF left = c - 16.0 * n - 10.0 * p;
  const QPointF right = c - 16.0 * n + 10.0 * p;
  const QPointF notch = c - 7.0 * n;
  const QColor dark(40, 40, 40);
  QPolygonF whole;
  whole << tip << left << notch << right;
  QPolygonF dark_half;
  dark_half << tip << left << notch;
  QPolygonF light_half;
  light_half << tip << notch << right;
  painter.setPen(QPen(QColor(255, 255, 255, 230), 3.0, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
  painter.setBrush(Qt::NoBrush);
  painter.drawPolygon(whole);
  painter.setPen(Qt::NoPen);
  painter.setBrush(dark);
  painter.drawPolygon(dark_half);
  painter.setBrush(QColor(255, 255, 255));
  painter.drawPolygon(light_half);
  painter.setPen(QPen(dark, 1.2, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
  painter.setBrush(Qt::NoBrush);
  painter.drawPolygon(whole);
  draw_label(painter, ratio, tip + 10.0 * n, QStringLiteral("N"), dark);
}

}  // namespace

QImage axes_picture(const struct mbvq_axes *axes, QSize pixels, double ratio, bool bottom_up) {
  /* painted in the format QPainter paints fastest, in logical pixels scaled
     by the painter (the sprites are copied in physical pixels), then
     converted to the RGBA8888 bytes the textures take */
  QImage painted(pixels, QImage::Format_ARGB32_Premultiplied);
  if (painted.isNull())
    return QImage();
  painted.fill(Qt::transparent);
  if (axes != nullptr && ratio > 0.0) {
    QPainter painter(&painted);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.scale(ratio, ratio);
    const QPointF centre(0.5 * pixels.width() / ratio, 0.5 * pixels.height() / ratio);
    if (axes->display_3d)
      draw_triad(painter, ratio, *axes, centre);
    else
      draw_north(painter, ratio, *axes, centre);
  }
  return texture_picture(painted, ratio, bottom_up);
}

QImage texture_picture(const QImage &painted, double ratio, bool bottom_up) {
  QImage picture = painted.convertToFormat(QImage::Format_RGBA8888_Premultiplied);
  if (ratio > 0.0)
    picture.setDevicePixelRatio(ratio);
  /* the rows swapped in place (QImage::flip() needs Qt 6.9, the OpenGL
     backend builds with Qt 6.4) */
  if (bottom_up) {
    const size_t bytes = static_cast<size_t>(picture.bytesPerLine());
    std::vector<uchar> row(bytes);
    for (int top = 0, bottom = picture.height() - 1; top < bottom; top++, bottom--) {
      std::memcpy(row.data(), picture.constScanLine(top), bytes);
      std::memcpy(picture.scanLine(top), picture.constScanLine(bottom), bytes);
      std::memcpy(picture.scanLine(bottom), row.data(), bytes);
    }
  }
  return picture;
}

QRect axes_rect(QSize pixels, double ratio) {
  const int side = static_cast<int>(std::lround(kSide * ratio));
  const int margin = static_cast<int>(std::lround(kMargin * ratio));
  return QRect(margin, pixels.height() - margin - side, side, side);
}

/* A change c of a unit vector's component, or of a pixel scale, moves an
   arrow by up to about kLength c / m logical pixels, m being the least
   length of a direction before it is made a unit vector: in 3D the smaller
   of the pixel scales, the least length of an arrow's direction (shown()),
   round which its shaft and cone are drawn (draw_arrow()), whatever the
   axes' directions; in 2D the smaller of the pixel scales and the length of
   north on the screen (draw_north()), which is short where north points
   mostly towards or away from the viewer, as near the edge of a globe
   (taken as at least 0.02, where its direction is barely defined). A letter
   beyond the tip turns with the arrow, which is at least 0.3 kLength long
   where the letter follows its direction, so it moves by up to about twice
   that. */
double axes_still(const struct mbvq_axes &axes, double ratio) {
  double least = std::min(axes.across, axes.upward);
  if (!axes.display_3d)
    least = std::min(least, std::max(std::hypot(axes.across * axes.north[0], axes.upward * axes.north[1]), 0.02));
  return kVisibleMove * least / (kLength * ratio);
}

QImage AxesPainter::picture(double ratio, bool bottom_up) {
  struct mbvq_axes now;
  if (!shown_ || !source_ || !(ratio > 0.0) || !source_(&now))
    return QImage();
  if (!valid_ || ratio != ratio_ || bottom_up != bottom_up_ || moved(now, axes_, ratio)) {
    const int side = static_cast<int>(std::lround(kSide * ratio));
    picture_ = axes_picture(&now, QSize(side, side), ratio, bottom_up);
    axes_ = now;
    valid_ = !picture_.isNull();
    ratio_ = ratio;
    bottom_up_ = bottom_up;
    pictures_++;
  }
  return valid_ ? picture_ : QImage();
}

bool AxesPainter::drawn(struct mbvq_axes *axes) const {
  if (!valid_)
    return false;
  *axes = axes_;
  return true;
}

void set_axes_default(bool shown) { axes_shown_default = shown; }

bool axes_default() { return axes_shown_default; }

}  // namespace mbvq
