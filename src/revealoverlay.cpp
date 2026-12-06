/**
@copyright Evgeny Sidorov 2026

This software is dual-licensed. Choose the appropriate license for your project.

1. The GNU GENERAL PUBLIC LICENSE, Version 3.0
     (see accompanying file [LICENSE-GPLv3.md](LICENSE-GPLv3.md) or copy at https://www.gnu.org/licenses/gpl-3.0.txt)

2. The GNU LESSER GENERAL PUBLIC LICENSE, Version 3.0
     (see accompanying file [LICENSE-LGPLv3.md](LICENSE-LGPLv3.md) or copy at https://www.gnu.org/licenses/lgpl-3.0.txt).

You may select, at your option, one of the above-listed licenses.

*/

/****************************************************************************/

/** @file uise/desktop/src/revealoverlay.cpp
*
*  Defines RevealOverlay – a sheet with a badge that covers a widget while its content loads and then reveals it.
*
*/

/****************************************************************************/

#include <algorithm>
#include <cmath>
#include <vector>

#include <QElapsedTimer>
#include <QEvent>
#include <QFont>
#include <QLayout>
#include <QLinearGradient>
#include <QList>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPaintEvent>
#include <QPen>
#include <QPixmap>
#include <QRadialGradient>
#include <QRandomGenerator>
#include <QRegion>
#include <QResizeEvent>
#include <QTimer>
#include <QVariantAnimation>
#include <QWheelEvent>

#include <uise/desktop/style.hpp>
#include <uise/desktop/revealbadge.hpp>
#include <uise/desktop/revealoverlay.hpp>

// Written as the literal namespace, see the comment in revealoverlay.hpp.
namespace uise {

namespace {

double clamp01(double v)
{
    return std::min(1.0,std::max(0.0,v));
}

double easeOutCubic(double t)
{
    const double u=1.0-clamp01(t);
    return 1.0-u*u*u;
}

double easeOutQuint(double t)
{
    const double u=1.0-clamp01(t);
    return 1.0-u*u*u*u*u;
}

double easeInQuad(double t)
{
    const double u=clamp01(t);
    return u*u;
}

// A gentle overshoot for the pop of the check marks.
double easeOutBack(double t)
{
    const double u=clamp01(t)-1.0;
    constexpr double c1=1.0;
    constexpr double c3=c1+1.0;
    return 1.0+c3*u*u*u+c1*u*u;
}

double hash01(int a, int b, int c=0)
{
    quint32 h=static_cast<quint32>(a)*374761393u
              +static_cast<quint32>(b)*668265263u
              +static_cast<quint32>(c)*2246822519u
              +1442695041u;
    h=(h^(h>>13))*1274126177u;
    h^=(h>>16);
    return static_cast<double>(h)/4294967295.0;
}

constexpr int GlyphCount=16;

// Polish the widget and all its children, so that a widget that is never shown gets its QSS
// metrics before its size hint is read.
void prepareHiddenWidget(QWidget* w)
{
    w->ensurePolished();
    const auto children=w->findChildren<QWidget*>();
    for (auto* child : children)
    {
        child->ensurePolished();
    }
}

// Lay out a widget that is never shown. Children come after their parents in findChildren(), so
// every layout is activated with the final size of its widget.
void activateLayouts(QWidget* w)
{
    if (w->layout()!=nullptr)
    {
        w->layout()->invalidate();
        w->layout()->activate();
    }
    const auto children=w->findChildren<QWidget*>();
    for (auto* child : children)
    {
        if (child->layout()!=nullptr)
        {
            child->layout()->invalidate();
            child->layout()->activate();
        }
    }
}

QPixmap renderWidget(QWidget* w, double dpr, QWidget::RenderFlags flags)
{
    const QSize size{std::max(1,static_cast<int>(std::ceil(w->width()*dpr))),
                     std::max(1,static_cast<int>(std::ceil(w->height()*dpr)))};
    QPixmap pixmap(size);
    pixmap.setDevicePixelRatio(dpr);
    pixmap.fill(Qt::transparent);
    QPainter painter(&pixmap);
    // No DrawWindowBackground: that would fill the corners outside a rounded QSS border with the
    // palette's window colour. A QSS background is drawn by the widget's styled background anyway.
    w->render(&painter,QPoint{},QRegion{},flags);
    return pixmap;
}

// Draws the part src (logical coordinates of the pixmap) scaled around its own centre and shifted.
void drawPart(QPainter& painter, const QPixmap& pixmap, const QRectF& src, const QPointF& shift, double opacity, double scale)
{
    if (opacity<=0.001 || pixmap.isNull() || src.isEmpty())
    {
        return;
    }
    const double dpr=pixmap.devicePixelRatio();
    const QRectF source{src.x()*dpr,src.y()*dpr,src.width()*dpr,src.height()*dpr};
    QRectF target{0.0,0.0,src.width()*scale,src.height()*scale};
    target.moveCenter(src.center()+shift);
    painter.setOpacity(opacity);
    painter.drawPixmap(target,pixmap,source);
}

} // anonymous namespace

//==========================================================================

class RevealOverlay_p
{
    public:

        enum class State : int
        {
            Idle,       // hidden
            Closed,     // covering, open() not called yet or the minimal closed time is not over
            Waiting,    // open() was called, waiting for the minimal closed time
            Opening     // the reveal is running
        };

        explicit RevealOverlay_p(QWidget* host)
            : host(host)
        {}

        QWidget* host;
        QWidget* badge=nullptr;

        State state=State::Idle;
        double introProgress=1.0;
        double revealProgress=0.0;
        QVariantAnimation* introAnim=nullptr;
        QVariantAnimation* revealAnim=nullptr;
        QTimer* holdTimer=nullptr;
        QElapsedTimer closedTimer;

        RevealOverlay::Effect effect=RevealOverlay::DefaultEffect;
        int introDurationMs=RevealOverlay::DefaultIntroDurationMs;
        int minClosedMs=RevealOverlay::DefaultMinClosedMs;
        int revealDurationMs=RevealOverlay::DefaultRevealDurationMs;
        double badgeTopRatio=RevealOverlay::DefaultBadgeTopRatio;
        int badgeMinTop=RevealOverlay::DefaultBadgeMinTop;
        int dissolveCellSize=RevealOverlay::DefaultDissolveCellSize;

        QColor sheetColor=QColor(0xD2,0xE2,0xEB);
        QColor glowColor=QColor(0xE4,0xF0,0xF3);
        QColor glyphColor=QColor(0x5F,0x9A,0x9C);

        // ---- cached layers, see ensureCaches() ----

        bool badgeDirty=true;
        bool layersDirty=true;
        double cacheDpr=0.0;

        QRectF badgeRect;           // overlay coordinates
        QPixmap badgeFull;          // the badge with its children
        QPixmap badgePlate;         // the badge alone: background, border, stitch
        bool badgeIsReveal=false;
        QRectF iconRect;            // badge coordinates
        QList<QRect> rowRects;      // badge coordinates
        QList<QRect> checkRects;    // badge coordinates

        QPixmap glow;
        QPointF glowCenter;

        QPixmap curtainLeft;
        QPixmap curtainRight;
        int curtainShadow=16;

        QPixmap glyphAtlas;
        int glyphCell=0;

        // ---- busy phase, see RevealOverlay::busyTick() ----

        double busyDensity=RevealOverlay::DefaultBusyDensity;
        int busyDelayMs=RevealOverlay::DefaultBusyDelayMs;
        int busyTickMs=RevealOverlay::DefaultBusyTickMs;
        int busyCellLifeMs=RevealOverlay::DefaultBusyCellLifeMs;
        double busyCellShrink=RevealOverlay::DefaultBusyCellShrink;
        QColor busyHoleColor=QColor(0xA5,0xC6,0xD7);
        bool badgeCentered=false;

        QTimer* busyStartTimer=nullptr;
        QTimer* busyTimer=nullptr;

        struct Spark
        {
            int i;
            int j;
            int age;    // 1..busyLifeTicks
        };
        std::vector<Spark> sparks;
        std::vector<quint8> sparkGrid;  // the age of the spark of each cell, 0: none
        int gridCols=0;
        int gridRows=0;
        int gridCell=0;
        int busyLifeTicks=9;

        bool busyAllowed() const noexcept
        {
            return effect==RevealOverlay::Effect::Dissolve && busyDensity>0.0;
        }

        void clearSparks()
        {
            sparks.clear();
            std::fill(sparkGrid.begin(),sparkGrid.end(),quint8{0});
        }

        // Fits the grid of the sparks to the size of the overlay; a new grid drops the sparks.
        // Returns true when it changed.
        bool ensureGrid(const QWidget* self)
        {
            const int cs=std::max(6,dissolveCellSize);
            const int cols=(self->width()+cs-1)/cs;
            const int rows=(self->height()+cs-1)/cs;
            if (cols==gridCols && rows==gridRows && cs==gridCell)
            {
                return false;
            }
            gridCols=cols;
            gridRows=rows;
            gridCell=cs;
            sparks.clear();
            sparkGrid.assign(static_cast<size_t>(std::max(0,cols*rows)),quint8{0});
            return true;
        }

        // How lit the cell is, 0..1: up and down again over the life of its spark.
        double sparkLevel(int i, int j) const
        {
            if (sparks.empty() || i<0 || j<0 || i>=gridCols || j>=gridRows)
            {
                return 0.0;
            }
            const int age=sparkGrid[static_cast<size_t>(j*gridCols+i)];
            if (age==0)
            {
                return 0.0;
            }
            // not M_PI: MSVC defines it only with _USE_MATH_DEFINES
            constexpr double Pi=3.14159265358979323846;
            return std::sin(Pi*static_cast<double>(age)/static_cast<double>(busyLifeTicks+1));
        }

        // The part of a cell the sheet still covers: the whole cell, or less while a shrinking spark is lit.
        QRectF sparkRect(const QRect& cell, double level) const
        {
            if (busyCellShrink<=0.0 || level<=0.0)
            {
                return QRectF(cell);
            }
            const double side=cell.width()*(1.0-busyCellShrink*level);
            QRectF r(0.0,0.0,side,side);
            r.moveCenter(QRectF(cell).center());
            return r;
        }

        bool hasHoleColor() const noexcept
        {
            return busyHoleColor.isValid() && busyHoleColor.alpha()>0;
        }

        // One cell with a spark, the way a cell of the dissolve clears, but coming back: it shrinks and fades towards a
        // hole (busyHoleColor, or the host when that has no colour) with a glyph flashing over it, then closes again.
        // With no shrink it is a tint and a glyph over the whole cell. sheetUnder: the sheet is painted under the cell
        // already (it must not be when the hole shows the host, see paintClosed()).
        void drawSparkCell(QPainter& painter, const QRect& cell, int i, int j, double level, bool sheetUnder) const
        {
            painter.setOpacity(1.0);
            if (busyCellShrink>0.0)
            {
                if (hasHoleColor())
                {
                    painter.fillRect(cell,busyHoleColor);
                }
                QColor part=sheetColor;
                part.setAlphaF(static_cast<float>(sheetColor.alphaF()*(1.0-0.5*busyCellShrink*level)));
                painter.fillRect(sparkRect(cell,level),part);
            }
            else
            {
                if (!sheetUnder)
                {
                    painter.fillRect(cell,sheetColor);
                }
                QColor tint=glyphColor;
                tint.setAlphaF(static_cast<float>(0.12*level*glyphColor.alphaF()));
                painter.fillRect(cell,tint);
            }
            drawSparkGlyph(painter,cell,i,j,level);
        }

        // A glyph that changes as the spark goes.
        void drawSparkGlyph(QPainter& painter, const QRect& cell, int i, int j, double level) const
        {
            if (level<=0.0)
            {
                return;
            }
            if (!glyphAtlas.isNull())
            {
                const int age=sparkGrid[static_cast<size_t>(j*gridCols+i)];
                const double atlasDpr=glyphAtlas.devicePixelRatio();
                const int g=static_cast<int>(hash01(i,j,age/2+7)*GlyphCount)%GlyphCount;
                painter.setOpacity(std::min(1.0,1.2*level));
                painter.drawPixmap(QRectF(cell),glyphAtlas,QRectF(g*glyphCell*atlasDpr,0.0,glyphCell*atlasDpr,glyphCell*atlasDpr));
                painter.setOpacity(1.0);
            }
        }

        // One step: every spark ages, the dead ones go, and new ones are lit while spawn is true.
        // Returns the region to repaint.
        QRegion stepSparks(const QWidget* self, bool spawn)
        {
            QRegion dirty;
            if (ensureGrid(self))
            {
                dirty+=self->rect();
            }
            const int cs=gridCell;

            for (auto it=sparks.begin();it!=sparks.end();)
            {
                dirty+=QRect(it->i*cs,it->j*cs,cs,cs);
                auto& cellAge=sparkGrid[static_cast<size_t>(it->j*gridCols+it->i)];
                if (++it->age>busyLifeTicks)
                {
                    cellAge=0;
                    it=sparks.erase(it);
                    continue;
                }
                cellAge=static_cast<quint8>(it->age);
                ++it;
            }

            const int cells=gridCols*gridRows;
            if (!spawn || cells<=0)
            {
                return dirty;
            }

            // A steady share of the cells is lit: as many are lit per step as die per step, ramping up from none.
            const int target=static_cast<int>(std::lround(busyDensity*cells));
            const int perStep=std::max(1,(target+busyLifeTicks-1)/busyLifeTicks);
            const QRectF calm=badgeRect.isEmpty() ? QRectF{} : badgeRect.adjusted(-cs,-cs,cs,cs);
            auto* rng=QRandomGenerator::global();
            int lit=0;
            for (int attempt=0;attempt<perStep*4 && lit<perStep && static_cast<int>(sparks.size())<target;attempt++)
            {
                const int i=rng->bounded(gridCols);
                const int j=rng->bounded(gridRows);
                auto& cellAge=sparkGrid[static_cast<size_t>(j*gridCols+i)];
                const QRect cell(i*cs,j*cs,cs,cs);
                if (cellAge!=0 || calm.intersects(QRectF(cell)))
                {
                    continue;
                }
                cellAge=1;
                sparks.push_back(Spark{i,j,1});
                dirty+=cell;
                ++lit;
            }

            // many small rectangles make a region costly to build and to clip by: repaint all instead
            if (sparks.size()>64)
            {
                return QRegion(self->rect());
            }
            return dirty;
        }

        //--------------------------------------------------------------------------

        // Centre of the effects that start from the badge: its icon, else the badge, else a point
        // where a badge would be.
        QPointF origin(const QWidget* self) const
        {
            if (!badgeRect.isEmpty())
            {
                if (!iconRect.isEmpty())
                {
                    return badgeRect.topLeft()+iconRect.center();
                }
                return badgeRect.center();
            }
            if (badgeCentered)
            {
                return QPointF{self->width()*0.5,self->height()*0.5};
            }
            return QPointF{self->width()*0.5,std::max<double>(badgeMinTop,self->height()*badgeTopRatio)+30.0};
        }

        void layoutBadge(const QWidget* self)
        {
            badgeRect=QRectF{};
            if (badge==nullptr)
            {
                return;
            }

            prepareHiddenWidget(badge);
            const int maxW=std::max(40,self->width()-24);
            const QSize hint=badge->sizeHint();
            const int bw=std::min(hint.width(),maxW);
            // a narrow overlay caps the width, word-wrapped rows then need more height
            const int bh=badge->hasHeightForWidth() ? std::max(hint.height(),badge->heightForWidth(bw)) : hint.height();
            badge->resize(bw,bh);
            activateLayouts(badge);

            // centred (a whole window, where a centred dialog stood before) or near the top (a content area)
            const int top=badgeCentered ? std::max(badgeMinTop,(self->height()-bh)/2)
                                        : std::max(badgeMinTop,static_cast<int>(self->height()*badgeTopRatio));
            badgeRect=QRectF(QPointF((self->width()-bw)*0.5,top),QSizeF(bw,bh));
        }

        void renderBadge(double dpr)
        {
            badgeFull=QPixmap{};
            badgePlate=QPixmap{};
            iconRect=QRectF{};
            rowRects.clear();
            checkRects.clear();
            badgeIsReveal=false;

            if (badge==nullptr || badgeRect.isEmpty())
            {
                return;
            }

            badgeFull=renderWidget(badge,dpr,QWidget::DrawChildren);

            if (auto* reveal=qobject_cast<RevealBadge*>(badge))
            {
                badgeIsReveal=true;
                badgePlate=renderWidget(badge,dpr,QWidget::RenderFlags{});
                iconRect=reveal->iconRect();
                rowRects=reveal->checkRowRects();
                checkRects=reveal->checkIconRects();
            }
        }

        void renderGlow(double dpr)
        {
            glow=QPixmap{};
            if (badgeRect.isEmpty() || !glowColor.isValid() || glowColor.alpha()==0)
            {
                return;
            }

            const double radius=std::max(badgeRect.width(),badgeRect.height())*0.9+40.0;
            const int side=static_cast<int>(std::ceil(radius*2.0));
            glow=QPixmap(QSize(side,side)*dpr);
            glow.setDevicePixelRatio(dpr);
            glow.fill(Qt::transparent);

            QPainter painter(&glow);
            painter.setRenderHint(QPainter::Antialiasing,true);
            QRadialGradient grad(QPointF(radius,radius),radius);
            QColor edge=glowColor;
            edge.setAlpha(0);
            grad.setColorAt(0.0,glowColor);
            grad.setColorAt(0.45,QColor(glowColor.red(),glowColor.green(),glowColor.blue(),glowColor.alpha()/2));
            grad.setColorAt(1.0,edge);
            painter.setPen(Qt::NoPen);
            painter.setBrush(grad);
            painter.drawEllipse(QPointF(radius,radius),radius,radius);

            glowCenter=badgeRect.center();
        }

        // Both halves of the sheet, glow included, exactly as the closed sheet looks, so the first
        // frame of the curtain matches the last closed one. The shadows are painted per frame, see
        // paintCurtain(). Only needed while the curtain is opening.
        void renderCurtain(const QWidget* self, double dpr)
        {
            curtainLeft=QPixmap{};
            curtainRight=QPixmap{};

            const int W=self->width();
            const int H=self->height();
            const int leftW=W/2;

            auto makeHalf=[&](int x, int w)
            {
                QPixmap pixmap(QSize(std::max(1,w),std::max(1,H))*dpr);
                pixmap.setDevicePixelRatio(dpr);
                pixmap.fill(Qt::transparent);

                QPainter painter(&pixmap);
                painter.fillRect(QRectF(0.0,0.0,w,H),sheetColor);

                if (!glow.isNull())
                {
                    // the glow in overlay coordinates, shifted into this half
                    const QSizeF glowSize(glow.width()/glow.devicePixelRatio(),glow.height()/glow.devicePixelRatio());
                    QRectF glowRect(QPointF{},glowSize);
                    glowRect.moveCenter(glowCenter-QPointF(x,0.0));
                    painter.drawPixmap(glowRect,glow,QRectF(QPointF{},QSizeF(glow.size())));
                }
                return pixmap;
            };

            curtainLeft=makeHalf(0,leftW);
            curtainRight=makeHalf(leftW,W-leftW);
        }

        void renderGlyphs(double dpr)
        {
            glyphAtlas=QPixmap{};
            glyphCell=dissolveCellSize;
            if (!glyphColor.isValid() || glyphColor.alpha()==0)
            {
                return;
            }

            glyphAtlas=QPixmap(QSize(glyphCell*GlyphCount,glyphCell)*dpr);
            glyphAtlas.setDevicePixelRatio(dpr);
            glyphAtlas.fill(Qt::transparent);

            QPainter painter(&glyphAtlas);
            painter.setRenderHint(QPainter::TextAntialiasing,true);
            QFont font(QStringLiteral("monospace"));
            font.setStyleHint(QFont::Monospace);
            font.setPixelSize(std::max(6,static_cast<int>(glyphCell*0.62)));
            painter.setFont(font);
            painter.setPen(glyphColor);
            const QString glyphs=QStringLiteral("0123456789ABCDEF");
            for (int i=0;i<GlyphCount;i++)
            {
                painter.drawText(QRectF(i*glyphCell,0,glyphCell,glyphCell),Qt::AlignCenter,glyphs.mid(i,1));
            }
        }

        void ensureCaches(const QWidget* self, double dpr)
        {
            if (dpr!=cacheDpr)
            {
                cacheDpr=dpr;
                badgeDirty=true;
                layersDirty=true;
            }

            if (badgeDirty)
            {
                badgeDirty=false;
                layersDirty=true;
                layoutBadge(self);
                renderBadge(dpr);
            }

            if (layersDirty)
            {
                layersDirty=false;
                renderGlow(dpr);
                curtainLeft=QPixmap{};
                curtainRight=QPixmap{};
                glyphAtlas=QPixmap{};
            }

            if (effect==RevealOverlay::Effect::Curtain && state==State::Opening && curtainLeft.isNull())
            {
                renderCurtain(self,dpr);
            }
            if (effect==RevealOverlay::Effect::Dissolve && glyphAtlas.isNull())
            {
                renderGlyphs(dpr);
            }
        }

        void releaseCaches()
        {
            curtainLeft=QPixmap{};
            curtainRight=QPixmap{};
            glyphAtlas=QPixmap{};
            busyStartTimer->stop();
            busyTimer->stop();
            clearSparks();
        }

        //--------------------------------------------------------------------------

        // The badge at the current intro progress, moved by shift and scaled around its centre.
        void drawBadge(QPainter& painter, double opacity, const QPointF& shift, double scale) const
        {
            if (badgeFull.isNull() || opacity<=0.001)
            {
                return;
            }

            const double i=introProgress;

            painter.save();
            const QPointF center=badgeRect.center()+shift;
            painter.translate(center);
            painter.scale(scale,scale);
            painter.translate(-badgeRect.width()*0.5,-badgeRect.height()*0.5);
            // from here on: badge coordinates

            const QRectF whole(0.0,0.0,badgeRect.width(),badgeRect.height());

            if (!badgeIsReveal)
            {
                const double a=easeOutCubic(i/0.6);
                drawPart(painter,badgeFull,whole,QPointF{},opacity*a,0.96+0.04*a);
                painter.restore();
                return;
            }

            // the plate
            {
                const double a=easeOutCubic(i/0.45);
                drawPart(painter,badgePlate,whole,QPointF{},opacity*a,0.96+0.04*a);
            }

            // the leading icon
            if (!iconRect.isEmpty())
            {
                const double a=easeOutCubic((i-0.1)/0.5);
                drawPart(painter,badgeFull,iconRect,QPointF{},opacity*a,0.9+0.1*a);
            }

            // the rows, one after another, each with the pop of its check mark
            const int n=static_cast<int>(rowRects.size());
            const double step=(n>1) ? 0.25/(n-1) : 0.0;
            for (int k=0;k<n;k++)
            {
                const double start=0.3+step*k;
                const double a=easeOutCubic((i-start)/0.45);
                const QPointF rowShift(6.0*(1.0-a),0.0);
                const QRect row=rowRects.at(k);
                const QRect check=(k<checkRects.size()) ? checkRects.at(k) : QRect{};

                painter.save();
                QRegion clip(row.translated(static_cast<int>(std::lround(rowShift.x())),0));
                if (!check.isEmpty())
                {
                    clip-=QRegion(check.translated(static_cast<int>(std::lround(rowShift.x())),0));
                }
                painter.setClipRegion(clip);
                drawPart(painter,badgeFull,row,rowShift,opacity*a,1.0);
                painter.restore();

                if (!check.isEmpty())
                {
                    const double t=(i-start-0.05)/0.4;
                    drawPart(painter,badgeFull,check,rowShift,opacity*easeOutCubic(t),0.6+0.4*easeOutBack(t));
                }
            }

            painter.restore();
        }

        void drawGlow(QPainter& painter, double opacity) const
        {
            if (glow.isNull() || opacity<=0.001)
            {
                return;
            }
            const QSizeF size(glow.width()/glow.devicePixelRatio(),glow.height()/glow.devicePixelRatio());
            QRectF target(QPointF{},size);
            target.moveCenter(glowCenter);
            painter.setOpacity(opacity);
            painter.drawPixmap(target,glow,QRectF(QPointF{},QSizeF(glow.size())));
        }

        //--------------------------------------------------------------------------

        // The closed sheet, with the sparks of the busy phase. The order (sheet, cells of the sparks, glow,
        // badge) is the one of paintDissolve() at its start, so the reveal begins with no visible switch.
        void paintClosed(QPainter& painter, const QRect& rect) const
        {
            painter.setOpacity(1.0);
            // holes that show the host: the sheet must not be painted under the cells of the sparks
            const bool uncover=busyCellShrink>0.0 && !hasHoleColor() && !sparks.empty();
            if (uncover)
            {
                QRegion sheet(rect);
                for (const auto& spark : sparks)
                {
                    sheet-=QRect(spark.i*gridCell,spark.j*gridCell,gridCell,gridCell);
                }
                painter.save();
                painter.setClipRegion(sheet,Qt::IntersectClip);
                painter.fillRect(rect,sheetColor);
                painter.restore();
            }
            else
            {
                painter.fillRect(rect,sheetColor);
            }

            for (const auto& spark : sparks)
            {
                const QRect cell(spark.i*gridCell,spark.j*gridCell,gridCell,gridCell);
                drawSparkCell(painter,cell,spark.i,spark.j,sparkLevel(spark.i,spark.j),!uncover);
            }
            painter.setOpacity(1.0);

            drawGlow(painter,easeOutCubic(introProgress/0.45));
            drawBadge(painter,1.0,QPointF{},1.0);
        }

        void paintSeal(QPainter& painter, const QRect& rect, double r) const
        {
            const double sheet=1.0-easeOutCubic((r-0.15)/0.85);
            painter.setOpacity(sheet);
            painter.fillRect(rect,sheetColor);
            drawGlow(painter,sheet*easeOutCubic(introProgress/0.45));

            const double lift=easeOutCubic(r/0.6);
            drawBadge(painter,1.0-lift,QPointF(0.0,-24.0*lift),1.0-0.04*lift);
        }

        void paintIris(QPainter& painter, const QRect& rect, const QPointF& c, double r) const
        {
            const double maxR=std::max({std::hypot(c.x()-rect.left(),c.y()-rect.top()),
                                        std::hypot(c.x()-rect.right(),c.y()-rect.top()),
                                        std::hypot(c.x()-rect.left(),c.y()-rect.bottom()),
                                        std::hypot(c.x()-rect.right(),c.y()-rect.bottom())})+8.0;
            const double radius=maxR*easeOutCubic(r);

            QPainterPath sheet;
            sheet.setFillRule(Qt::OddEvenFill);
            sheet.addRect(QRectF(rect).adjusted(-1,-1,1,1));
            sheet.addEllipse(c,radius,radius);

            painter.setOpacity(1.0);
            painter.setRenderHint(QPainter::Antialiasing,true);
            painter.setPen(Qt::NoPen);
            painter.setBrush(sheetColor);
            painter.drawPath(sheet);

            // a soft shadow of the sheet's edge onto the content
            if (radius>4.0)
            {
                painter.setBrush(Qt::NoBrush);
                const struct { double inset; double width; int alpha; } rings[]={{1.0,2.0,26},{3.0,4.0,14},{6.5,6.0,7}};
                for (const auto& ring : rings)
                {
                    const double rr=radius-ring.inset;
                    if (rr<=0.0)
                    {
                        continue;
                    }
                    painter.setPen(QPen(QColor(0,0,0,ring.alpha),ring.width));
                    painter.drawEllipse(c,rr,rr);
                }
            }
            painter.setRenderHint(QPainter::Antialiasing,false);

            const double fade=1.0-easeOutCubic(r/0.25);
            drawGlow(painter,fade*easeOutCubic(introProgress/0.45));
            drawBadge(painter,fade,QPointF{},1.0);
        }

        void paintDissolve(QPainter& painter, const QRect& rect, const QPointF& c, double r) const
        {
            const int cs=std::max(6,dissolveCellSize);
            const int cols=(rect.width()+cs-1)/cs;
            const int rows=(rect.height()+cs-1)/cs;
            const double maxD=std::max({std::hypot(c.x(),c.y()),
                                        std::hypot(rect.width()-c.x(),c.y()),
                                        std::hypot(c.x(),rect.height()-c.y()),
                                        std::hypot(rect.width()-c.x(),rect.height()-c.y())});
            constexpr double cellTime=0.30;
            constexpr double jitterSpan=0.12;
            const double spread=1.0-cellTime-jitterSpan;

            painter.setOpacity(1.0);
            QColor fill=sheetColor;
            const int baseAlpha=sheetColor.alpha();
            const bool glyphs=!glyphAtlas.isNull();
            const double atlasDpr=glyphs ? glyphAtlas.devicePixelRatio() : 1.0;

            for (int j=0;j<rows;j++)
            {
                for (int i=0;i<cols;i++)
                {
                    const QPointF center((i+0.5)*cs,(j+0.5)*cs);
                    const double d=std::hypot(center.x()-c.x(),center.y()-c.y())/std::max(1.0,maxD);
                    const double start=d*spread+hash01(i,j)*jitterSpan;
                    const double local=clamp01((r-start)/cellTime);
                    if (local>=1.0)
                    {
                        continue;
                    }

                    const QRect cell(i*cs,j*cs,cs,cs);
                    // a spark of the busy phase keeps going on a cell the wave has not reached yet
                    const double level=(cs==gridCell) ? sparkLevel(i,j) : 0.0;
                    if (local<=0.0)
                    {
                        if (level>0.0)
                        {
                            drawSparkCell(painter,cell,i,j,level,false);
                        }
                        else
                        {
                            fill.setAlpha(baseAlpha);
                            painter.fillRect(cell,fill);
                        }
                        continue;
                    }

                    // a cell that was shrunk by its spark does not grow back before it clears
                    const double gone=std::max(easeInQuad(local),busyCellShrink*level);
                    const double side=cs*(1.0-gone);
                    QRectF shrunk(0.0,0.0,side,side);
                    shrunk.moveCenter(center);
                    fill.setAlpha(static_cast<int>(baseAlpha*(1.0-gone)));
                    painter.fillRect(shrunk,fill);

                    // a glyph flashes on the cell while it starts to clear
                    if (glyphs && local<0.45)
                    {
                        const int g=static_cast<int>(hash01(i,j,static_cast<int>(local*6.0))*GlyphCount)%GlyphCount;
                        painter.setOpacity(1.0-local/0.45);
                        painter.drawPixmap(QRectF(cell),glyphAtlas,QRectF(g*glyphCell*atlasDpr,0.0,glyphCell*atlasDpr,glyphCell*atlasDpr));
                        painter.setOpacity(1.0);
                    }
                }
            }

            const double fade=1.0-easeOutCubic(r/0.2);
            drawGlow(painter,fade*easeOutCubic(introProgress/0.45));
            drawBadge(painter,fade,QPointF{},1.0);
        }

        void paintCurtain(QPainter& painter, const QRect& rect, double r) const
        {
            const int W=rect.width();
            const int H=rect.height();
            const int leftW=W/2;
            const double shadow=curtainShadow;
            const double travel=std::max(leftW,W-leftW)+shadow+4.0;
            const double m=easeOutQuint((r-0.12)/0.88)*travel;

            painter.setOpacity(1.0);

            // The shadows each half casts on the content go first, so they show only in the gap,
            // and grow with it instead of appearing as a seam on the first frame.
            if (m>0.5)
            {
                const int alpha=static_cast<int>(40.0*clamp01(m/(2.0*shadow)));
                const double leftEdge=leftW-m;
                const double rightEdge=leftW+m;

                QLinearGradient fromLeft(QPointF(leftEdge,0.0),QPointF(leftEdge+shadow,0.0));
                fromLeft.setColorAt(0.0,QColor(0,0,0,alpha));
                fromLeft.setColorAt(1.0,QColor(0,0,0,0));
                painter.fillRect(QRectF(leftEdge,0.0,shadow,H),fromLeft);

                QLinearGradient fromRight(QPointF(rightEdge,0.0),QPointF(rightEdge-shadow,0.0));
                fromRight.setColorAt(0.0,QColor(0,0,0,alpha));
                fromRight.setColorAt(1.0,QColor(0,0,0,0));
                painter.fillRect(QRectF(rightEdge-shadow,0.0,shadow,H),fromRight);
            }

            if (!curtainLeft.isNull())
            {
                const QSizeF size(curtainLeft.width()/curtainLeft.devicePixelRatio(),curtainLeft.height()/curtainLeft.devicePixelRatio());
                painter.drawPixmap(QRectF(QPointF(-m,0.0),size),curtainLeft,QRectF(QPointF{},QSizeF(curtainLeft.size())));
            }
            if (!curtainRight.isNull())
            {
                const QSizeF size(curtainRight.width()/curtainRight.devicePixelRatio(),curtainRight.height()/curtainRight.devicePixelRatio());
                painter.drawPixmap(QRectF(QPointF(leftW+m,0.0),size),curtainRight,QRectF(QPointF{},QSizeF(curtainRight.size())));
            }

            const double fade=1.0-easeOutCubic(r/0.25);
            drawBadge(painter,fade,QPointF{},1.0);
        }

        void stopAll()
        {
            holdTimer->stop();
            introAnim->stop();
            revealAnim->stop();
            busyStartTimer->stop();
            busyTimer->stop();
            clearSparks();
        }
};

//==========================================================================

RevealOverlay::RevealOverlay(QWidget* host)
    : QFrame(host),
      pimpl(std::make_unique<RevealOverlay_p>(host))
{
    Q_ASSERT(host!=nullptr);

    setObjectName("revealOverlay");
    setFocusPolicy(Qt::NoFocus);
    setAttribute(Qt::WA_NoSystemBackground);

    pimpl->introAnim=new QVariantAnimation(this);
    pimpl->introAnim->setStartValue(0.0);
    pimpl->introAnim->setEndValue(1.0);
    connect(
        pimpl->introAnim,
        &QVariantAnimation::valueChanged,
        this,
        [this](const QVariant& value)
        {
            if (pimpl->state==RevealOverlay_p::State::Idle)
            {
                return;
            }
            pimpl->introProgress=value.toDouble();
            update();
        }
    );

    pimpl->revealAnim=new QVariantAnimation(this);
    pimpl->revealAnim->setStartValue(0.0);
    pimpl->revealAnim->setEndValue(1.0);
    connect(
        pimpl->revealAnim,
        &QVariantAnimation::valueChanged,
        this,
        [this](const QVariant& value)
        {
            if (pimpl->state!=RevealOverlay_p::State::Opening)
            {
                return;
            }
            pimpl->revealProgress=value.toDouble();
            update();
        }
    );
    connect(
        pimpl->revealAnim,
        &QVariantAnimation::finished,
        this,
        [this]()
        {
            // dismiss()/showClosed() stop the animation too, and stop() may report finished():
            // only a run that is still the current one counts.
            if (pimpl->state!=RevealOverlay_p::State::Opening)
            {
                return;
            }
            pimpl->state=RevealOverlay_p::State::Idle;
            pimpl->introAnim->stop();
            hide();
            pimpl->releaseCaches();
            emit finished();
        }
    );

    pimpl->holdTimer=new QTimer(this);
    pimpl->holdTimer->setSingleShot(true);
    connect(
        pimpl->holdTimer,
        &QTimer::timeout,
        this,
        [this]()
        {
            if (pimpl->state==RevealOverlay_p::State::Waiting)
            {
                startOpening();
            }
        }
    );

    // The busy phase starts once the intro is over and the content is still not ready (see showClosed()).
    pimpl->busyStartTimer=new QTimer(this);
    pimpl->busyStartTimer->setSingleShot(true);
    connect(
        pimpl->busyStartTimer,
        &QTimer::timeout,
        this,
        [this]()
        {
            if (pimpl->state!=RevealOverlay_p::State::Closed || !pimpl->busyAllowed())
            {
                return;
            }
            pimpl->busyLifeTicks=std::clamp(pimpl->busyCellLifeMs/std::max(1,pimpl->busyTickMs),2,255);
            pimpl->busyTimer->start(pimpl->busyTickMs);
        }
    );

    pimpl->busyTimer=new QTimer(this);
    pimpl->busyTimer->setTimerType(Qt::CoarseTimer);
    connect(pimpl->busyTimer,&QTimer::timeout,this,&RevealOverlay::busyTick);

    setGeometry(host->rect());
    host->installEventFilter(this);

    hide();
}

//--------------------------------------------------------------------------

void RevealOverlay::busyTick()
{
    using State=RevealOverlay_p::State;

    if (pimpl->state==State::Idle)
    {
        pimpl->busyTimer->stop();
        pimpl->clearSparks();
        return;
    }

    // New sparks only while the content is not ready; after open() the lit ones fade out, and while the reveal
    // runs they keep ageing under it (its own frames repaint everything, so no update here).
    const bool spawn=pimpl->state==State::Closed && pimpl->busyAllowed();
    const QRegion dirty=pimpl->stepSparks(this,spawn);
    if (pimpl->state!=State::Opening && !dirty.isEmpty())
    {
        update(dirty);
    }
    if (!spawn && pimpl->sparks.empty())
    {
        pimpl->busyTimer->stop();
    }
}

//--------------------------------------------------------------------------

RevealOverlay::~RevealOverlay()
{
}

//--------------------------------------------------------------------------

RevealOverlay* RevealOverlay::install(QWidget* host)
{
    if (host==nullptr)
    {
        return nullptr;
    }

    auto* overlay=find(host);
    if (overlay!=nullptr)
    {
        return overlay;
    }

    overlay=new RevealOverlay(host);

    // Push QSS-supplied values (qproperty-*) into effect now: a widget that is not shown until
    // the first load never goes through Qt's show-triggered polish.
    Style::updateWidgetStyle(overlay);
    Style::repolishRecursive(overlay);
    overlay->ensurePolished();

    return overlay;
}

//--------------------------------------------------------------------------

RevealOverlay* RevealOverlay::find(QWidget* host)
{
    if (host==nullptr)
    {
        return nullptr;
    }
    return host->findChild<RevealOverlay*>(QString{},Qt::FindDirectChildrenOnly);
}

//--------------------------------------------------------------------------

QWidget* RevealOverlay::host() const noexcept
{
    return pimpl->host;
}

//--------------------------------------------------------------------------

void RevealOverlay::setBadge(QWidget* badge)
{
    if (pimpl->badge==badge)
    {
        return;
    }

    if (pimpl->badge!=nullptr)
    {
        pimpl->badge->deleteLater();
        pimpl->badge=nullptr;
    }

    if (badge!=nullptr)
    {
        // Never shown, only rendered, see ensureCaches().
        badge->setParent(this);
        badge->hide();
        badge->setAttribute(Qt::WA_TransparentForMouseEvents,true);
        pimpl->badge=badge;
    }

    pimpl->badgeDirty=true;
    update();
}

//--------------------------------------------------------------------------

QWidget* RevealOverlay::badge() const noexcept
{
    return pimpl->badge;
}

//--------------------------------------------------------------------------

void RevealOverlay::showClosed()
{
    pimpl->stopAll();

    setGeometry(pimpl->host->rect());
    pimpl->state=RevealOverlay_p::State::Closed;
    pimpl->revealProgress=0.0;
    pimpl->badgeDirty=true;
    setAttribute(Qt::WA_TransparentForMouseEvents,false);

    pimpl->closedTimer.start();
    if (pimpl->introDurationMs>0)
    {
        pimpl->introProgress=0.0;
        pimpl->introAnim->setDuration(pimpl->introDurationMs);
        pimpl->introAnim->start();
    }
    else
    {
        pimpl->introProgress=1.0;
    }

    if (pimpl->busyAllowed())
    {
        pimpl->busyStartTimer->start(pimpl->introDurationMs+pimpl->busyDelayMs);
    }

    raise();
    show();
    update();
}

//--------------------------------------------------------------------------

void RevealOverlay::open()
{
    if (pimpl->state!=RevealOverlay_p::State::Closed)
    {
        // Idle: nothing to open; Waiting/Opening: already on the way.
        return;
    }

    const qint64 remaining=static_cast<qint64>(pimpl->minClosedMs)-pimpl->closedTimer.elapsed();
    if (remaining>0)
    {
        pimpl->state=RevealOverlay_p::State::Waiting;
        pimpl->holdTimer->start(static_cast<int>(remaining));
        return;
    }

    startOpening();
}

//--------------------------------------------------------------------------

void RevealOverlay::startOpening()
{
    if (pimpl->revealDurationMs<=0)
    {
        pimpl->state=RevealOverlay_p::State::Idle;
        pimpl->introAnim->stop();
        hide();
        pimpl->releaseCaches();
        emit opening();
        emit finished();
        return;
    }

    pimpl->state=RevealOverlay_p::State::Opening;
    pimpl->revealProgress=0.0;
    setAttribute(Qt::WA_TransparentForMouseEvents,true);
    emit opening();
    if (pimpl->state!=RevealOverlay_p::State::Opening)
    {
        // a slot of opening() called dismiss() or showClosed()
        return;
    }
    pimpl->revealAnim->setDuration(pimpl->revealDurationMs);
    pimpl->revealAnim->start();
    update();
}

//--------------------------------------------------------------------------

void RevealOverlay::dismiss()
{
    // The state goes first: stop() of the animation may report finished().
    pimpl->state=RevealOverlay_p::State::Idle;
    pimpl->stopAll();
    hide();
    pimpl->releaseCaches();
}

//--------------------------------------------------------------------------

bool RevealOverlay::isActive() const noexcept
{
    return pimpl->state!=RevealOverlay_p::State::Idle;
}

//--------------------------------------------------------------------------

bool RevealOverlay::isOpening() const noexcept
{
    return pimpl->state==RevealOverlay_p::State::Opening;
}

//--------------------------------------------------------------------------

RevealOverlay::Effect RevealOverlay::effect() const noexcept
{
    return pimpl->effect;
}

void RevealOverlay::setEffect(Effect value)
{
    pimpl->effect=value;
    update();
}

//--------------------------------------------------------------------------

QString RevealOverlay::effectName() const
{
    switch (pimpl->effect)
    {
        case (Effect::Seal): return QStringLiteral("seal");
        case (Effect::Iris): return QStringLiteral("iris");
        case (Effect::Dissolve): return QStringLiteral("dissolve");
        case (Effect::Curtain): return QStringLiteral("curtain");
    }
    return QStringLiteral("dissolve");
}

void RevealOverlay::setEffectName(const QString& name)
{
    const auto n=name.trimmed().toLower();
    if (n==QLatin1String("seal"))
    {
        setEffect(Effect::Seal);
    }
    else if (n==QLatin1String("iris"))
    {
        setEffect(Effect::Iris);
    }
    else if (n==QLatin1String("dissolve"))
    {
        setEffect(Effect::Dissolve);
    }
    else if (n==QLatin1String("curtain"))
    {
        setEffect(Effect::Curtain);
    }
}

//--------------------------------------------------------------------------

int RevealOverlay::introDurationMs() const noexcept
{
    return pimpl->introDurationMs;
}

void RevealOverlay::setIntroDurationMs(int value)
{
    pimpl->introDurationMs=std::max(0,value);
}

//--------------------------------------------------------------------------

int RevealOverlay::minClosedMs() const noexcept
{
    return pimpl->minClosedMs;
}

void RevealOverlay::setMinClosedMs(int value)
{
    pimpl->minClosedMs=std::max(0,value);
}

//--------------------------------------------------------------------------

int RevealOverlay::revealDurationMs() const noexcept
{
    return pimpl->revealDurationMs;
}

void RevealOverlay::setRevealDurationMs(int value)
{
    pimpl->revealDurationMs=std::max(0,value);
}

//--------------------------------------------------------------------------

double RevealOverlay::badgeTopRatio() const noexcept
{
    return pimpl->badgeTopRatio;
}

void RevealOverlay::setBadgeTopRatio(double value)
{
    pimpl->badgeTopRatio=clamp01(value);
    pimpl->badgeDirty=true;
    update();
}

//--------------------------------------------------------------------------

int RevealOverlay::badgeMinTop() const noexcept
{
    return pimpl->badgeMinTop;
}

void RevealOverlay::setBadgeMinTop(int value)
{
    pimpl->badgeMinTop=std::max(0,value);
    pimpl->badgeDirty=true;
    update();
}

//--------------------------------------------------------------------------

int RevealOverlay::dissolveCellSize() const noexcept
{
    return pimpl->dissolveCellSize;
}

void RevealOverlay::setDissolveCellSize(int value)
{
    pimpl->dissolveCellSize=std::max(6,value);
    pimpl->layersDirty=true;
    update();
}

//--------------------------------------------------------------------------

QColor RevealOverlay::sheetColor() const
{
    return pimpl->sheetColor;
}

void RevealOverlay::setSheetColor(const QColor& color)
{
    pimpl->sheetColor=color;
    pimpl->layersDirty=true;
    update();
}

//--------------------------------------------------------------------------

QColor RevealOverlay::glowColor() const
{
    return pimpl->glowColor;
}

void RevealOverlay::setGlowColor(const QColor& color)
{
    pimpl->glowColor=color;
    pimpl->layersDirty=true;
    update();
}

//--------------------------------------------------------------------------

QColor RevealOverlay::glyphColor() const
{
    return pimpl->glyphColor;
}

void RevealOverlay::setGlyphColor(const QColor& color)
{
    pimpl->glyphColor=color;
    pimpl->layersDirty=true;
    update();
}

//--------------------------------------------------------------------------

double RevealOverlay::busyDensity() const noexcept
{
    return pimpl->busyDensity;
}

void RevealOverlay::setBusyDensity(double value)
{
    pimpl->busyDensity=std::clamp(value,0.0,0.5);
}

//--------------------------------------------------------------------------

int RevealOverlay::busyDelayMs() const noexcept
{
    return pimpl->busyDelayMs;
}

void RevealOverlay::setBusyDelayMs(int value)
{
    pimpl->busyDelayMs=std::max(0,value);
}

//--------------------------------------------------------------------------

int RevealOverlay::busyTickMs() const noexcept
{
    return pimpl->busyTickMs;
}

void RevealOverlay::setBusyTickMs(int value)
{
    pimpl->busyTickMs=std::max(16,value);
}

//--------------------------------------------------------------------------

int RevealOverlay::busyCellLifeMs() const noexcept
{
    return pimpl->busyCellLifeMs;
}

void RevealOverlay::setBusyCellLifeMs(int value)
{
    pimpl->busyCellLifeMs=std::max(0,value);
}

//--------------------------------------------------------------------------

double RevealOverlay::busyCellShrink() const noexcept
{
    return pimpl->busyCellShrink;
}

void RevealOverlay::setBusyCellShrink(double value)
{
    pimpl->busyCellShrink=std::clamp(value,0.0,1.0);
}

//--------------------------------------------------------------------------

QColor RevealOverlay::busyHoleColor() const
{
    return pimpl->busyHoleColor;
}

void RevealOverlay::setBusyHoleColor(const QColor& color)
{
    pimpl->busyHoleColor=color;
    update();
}

//--------------------------------------------------------------------------

bool RevealOverlay::isBadgeCentered() const noexcept
{
    return pimpl->badgeCentered;
}

void RevealOverlay::setBadgeCentered(bool enable)
{
    pimpl->badgeCentered=enable;
    pimpl->badgeDirty=true;
    update();
}

//--------------------------------------------------------------------------

bool RevealOverlay::isBusyAnimating() const noexcept
{
    return pimpl->busyTimer->isActive();
}

//--------------------------------------------------------------------------

void RevealOverlay::calmBusy(int resumeAfterMs)
{
    pimpl->busyStartTimer->stop();
    pimpl->busyTimer->stop();
    pimpl->clearSparks();

    // resumes through the same start as after the intro (it checks the state and the effect again when it fires)
    if (resumeAfterMs>=0 && pimpl->state==RevealOverlay_p::State::Closed && pimpl->busyAllowed())
    {
        pimpl->busyStartTimer->start(resumeAfterMs);
    }
    update();
}

//--------------------------------------------------------------------------

void RevealOverlay::resizeEvent(QResizeEvent* event)
{
    QFrame::resizeEvent(event);
    pimpl->badgeDirty=true;
}

//--------------------------------------------------------------------------

void RevealOverlay::changeEvent(QEvent* event)
{
    QFrame::changeEvent(event);

    // A theme reload repolishes the badge too: render it again.
    if (event->type()==QEvent::StyleChange || event->type()==QEvent::PaletteChange || event->type()==QEvent::FontChange)
    {
        pimpl->badgeDirty=true;
        update();
    }
}

//--------------------------------------------------------------------------

bool RevealOverlay::eventFilter(QObject* watched, QEvent* event)
{
    if (watched!=pimpl->host)
    {
        return QFrame::eventFilter(watched,event);
    }

    switch (event->type())
    {
        case (QEvent::Resize):
        {
            setGeometry(pimpl->host->rect());
        }
        break;

        case (QEvent::ChildAdded):
        case (QEvent::Show):
        {
            // Keep the overlay on top even if the host adds children after install().
            if (pimpl->state!=RevealOverlay_p::State::Idle)
            {
                raise();
            }
        }
        break;

        default:
            break;
    }

    return QFrame::eventFilter(watched,event);
}

//--------------------------------------------------------------------------

void RevealOverlay::mousePressEvent(QMouseEvent* event)
{
    event->accept();
}

void RevealOverlay::mouseReleaseEvent(QMouseEvent* event)
{
    event->accept();
}

void RevealOverlay::mouseDoubleClickEvent(QMouseEvent* event)
{
    event->accept();
}

void RevealOverlay::mouseMoveEvent(QMouseEvent* event)
{
    event->accept();
}

void RevealOverlay::wheelEvent(QWheelEvent* event)
{
    event->accept();
}

//--------------------------------------------------------------------------

void RevealOverlay::paintEvent(QPaintEvent*)
{
    if (pimpl->state==RevealOverlay_p::State::Idle || width()<=0 || height()<=0)
    {
        return;
    }

    pimpl->ensureCaches(this,devicePixelRatioF());

    QPainter painter(this);
    painter.setRenderHint(QPainter::SmoothPixmapTransform,true);
    const QRect r=rect();

    if (pimpl->state!=RevealOverlay_p::State::Opening)
    {
        pimpl->paintClosed(painter,r);
        return;
    }

    const double progress=pimpl->revealProgress;
    switch (pimpl->effect)
    {
        case (Effect::Seal):
            pimpl->paintSeal(painter,r,progress);
            break;

        case (Effect::Iris):
            pimpl->paintIris(painter,r,pimpl->origin(this),progress);
            break;

        case (Effect::Dissolve):
            pimpl->paintDissolve(painter,r,pimpl->origin(this),progress);
            break;

        case (Effect::Curtain):
            pimpl->paintCurtain(painter,r,progress);
            break;
    }
}

//--------------------------------------------------------------------------

} // namespace uise
