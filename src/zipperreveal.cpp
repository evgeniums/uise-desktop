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

/** @file uise/desktop/src/zipperreveal.cpp
*
*  Defines ZipperReveal – a zipper that opens from the bottom up and reveals the widget under it.
*
*/

/****************************************************************************/

#include <algorithm>
#include <cmath>
#include <vector>

#include <QEvent>
#include <QElapsedTimer>
#include <QGraphicsOpacityEffect>
#include <QHash>
#include <QImage>
#include <QLineF>
#include <QLinearGradient>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPaintEvent>
#include <QPen>
#include <QPixmap>
#include <QPolygonF>
#include <QResizeEvent>
#include <QTimer>
#include <QTransform>
#include <QVariantAnimation>
#include <QWheelEvent>

#include <uise/desktop/style.hpp>
#include <uise/desktop/zipperreveal.hpp>

// Written as the literal namespace, see the comment in zipperreveal.hpp.
namespace uise {

namespace {

constexpr double Pi=3.14159265358979323846;

// Edge length of one texture tile in logical px. Every periodic pattern below has a period that
// divides it, so the tile repeats without a seam.
constexpr int TileSize=96;

// Vertical step of the polylines that form the edges of the halves.
constexpr double SampleStep=6.0;

// Share of the animation time in which the slider travels from the bottom to the top.
constexpr double SliderEnd=0.80;

// Moment at which the halves start sliding out sideways. It is before SliderEnd on purpose:
// the two movements overlap, so the motion has no pause when the slider reaches the top.
constexpr double SlideStart=0.68;

// Share of the animation time in which the opening below the slider grows from nothing, so the
// closed zipper is exactly closed.
constexpr double SpreadRamp=0.05;

double clamp01(double v)
{
    return std::min(1.0,std::max(0.0,v));
}

double easeInOutSine(double t)
{
    return 0.5-0.5*std::cos(Pi*clamp01(t));
}

//--------------------------------------------------------------------------
// Fabric textures
//--------------------------------------------------------------------------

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

int wrap(int v, int size)
{
    const int r=v%size;
    return r<0 ? r+size : r;
}

// Per-pixel noise that repeats with the tile, so it has no seam either.
double tileNoise(double lx, double ly)
{
    return hash01(wrap(static_cast<int>(std::floor(lx)),TileSize),wrap(static_cast<int>(std::floor(ly)),TileSize));
}

// Returns the share (0..1) of the shade colour at a point of the tile.
double textureValueAt(ZipperReveal::Texture texture, double lx, double ly)
{
    switch (texture)
    {
        case (ZipperReveal::Texture::Plain):
        {
            return 0.0;
        }

        case (ZipperReveal::Texture::Grid):
        {
            // a dot every 8px and a hairline every 48px, both periods divide TileSize
            constexpr double dotStep=8.0;
            constexpr double lineStep=48.0;
            const double dx=std::fmod(lx,dotStep);
            const double dy=std::fmod(ly,dotStep);
            const double d=std::hypot(std::min(dx,dotStep-dx),std::min(dy,dotStep-dy));
            const double dot=clamp01(1.3-d);
            const double line=(std::fmod(lx,lineStep)<1.0 || std::fmod(ly,lineStep)<1.0) ? 0.45 : 0.0;
            return std::max(dot,line);
        }

        case (ZipperReveal::Texture::Canvas):
        {
            // threads: in a checkerboard of 3px cells the horizontal or the vertical thread is on top
            const double a=0.5+0.5*std::sin(2.0*Pi*lx/3.0);
            const double b=0.5+0.5*std::sin(2.0*Pi*ly/3.0);
            const int cell=(static_cast<int>(std::floor(lx/3.0))+static_cast<int>(std::floor(ly/3.0)))&1;
            return clamp01(0.55*(cell ? a : b)+0.20*tileNoise(lx,ly));
        }

        case (ZipperReveal::Texture::Denim):
        {
            const double twill=0.5+0.5*std::sin(2.0*Pi*(lx+ly)/4.0);
            return clamp01(0.55*twill+0.35*tileNoise(lx,ly));
        }

        case (ZipperReveal::Texture::Felt):
        {
            return clamp01(0.45*tileNoise(lx,ly));
        }

        case (ZipperReveal::Texture::Leather):
        {
            // Worley noise on a wrapped 4x4 grid: the dark creases are where two nearest feature
            // points are almost equally far.
            constexpr int cells=4;
            constexpr double cellSize=static_cast<double>(TileSize)/cells;
            const double px=std::fmod(lx,static_cast<double>(TileSize));
            const double py=std::fmod(ly,static_cast<double>(TileSize));
            const int cx=static_cast<int>(std::floor(px/cellSize));
            const int cy=static_cast<int>(std::floor(py/cellSize));
            double d1=1e9;
            double d2=1e9;
            for (int j=-1;j<=1;++j)
            {
                for (int i=-1;i<=1;++i)
                {
                    const int nx=cx+i;
                    const int ny=cy+j;
                    const int wx=wrap(nx,cells);
                    const int wy=wrap(ny,cells);
                    const double fx=(nx+hash01(wx,wy,0))*cellSize;
                    const double fy=(ny+hash01(wx,wy,1))*cellSize;
                    const double d=std::hypot(px-fx,py-fy);
                    if (d<d1)
                    {
                        d2=d1;
                        d1=d;
                    }
                    else if (d<d2)
                    {
                        d2=d;
                    }
                }
            }
            const double crease=clamp01(1.0-(d2-d1)/4.0);
            return clamp01(0.9*crease*crease+0.1*tileNoise(lx,ly));
        }
    }
    return 0.0;
}

QRgb mixColors(const QColor& base, const QColor& shade, double t)
{
    auto lerp=[t](int a, int b)
    {
        return static_cast<int>(std::lround(a+(b-a)*t));
    };
    return qPremultiply(qRgba(
        lerp(base.red(),shade.red()),
        lerp(base.green(),shade.green()),
        lerp(base.blue(),shade.blue()),
        lerp(base.alpha(),shade.alpha())
    ));
}

// One tile for every distinct (texture, colours, device pixel ratio) is made once and shared by
// all overlays: it takes some ten thousand pixel evaluations, which must not happen on a frame.
QPixmap textureTile(ZipperReveal::Texture texture, const QColor& base, const QColor& shade, double dpr)
{
    // Deliberately never destroyed: a QPixmap that is destroyed after the QGuiApplication is gone is a
    // crash at exit on some platforms. At most 16 small tiles are held.
    static auto* cachePtr=new QHash<QString,QPixmap>();
    auto& cache=*cachePtr;

    const auto key=QStringLiteral("%1|%2|%3|%4")
                         .arg(static_cast<int>(texture))
                         .arg(base.name(QColor::HexArgb))
                         .arg(shade.name(QColor::HexArgb))
                         .arg(static_cast<int>(std::lround(dpr*100.0)));

    auto it=cache.constFind(key);
    if (it!=cache.constEnd())
    {
        return it.value();
    }

    const int px=std::max(1,static_cast<int>(std::lround(TileSize*dpr)));
    QImage img(px,px,QImage::Format_ARGB32_Premultiplied);
    for (int y=0;y<px;++y)
    {
        auto* line=reinterpret_cast<QRgb*>(img.scanLine(y));
        const double ly=(y+0.5)/dpr;
        for (int x=0;x<px;++x)
        {
            const double lx=(x+0.5)/dpr;
            line[x]=mixColors(base,shade,textureValueAt(texture,lx,ly));
        }
    }

    if (cache.size()>16)
    {
        cache.clear();
    }
    auto pixmap=QPixmap::fromImage(img);
    cache.insert(key,pixmap);
    return pixmap;
}

//--------------------------------------------------------------------------
// Geometry of one frame
//--------------------------------------------------------------------------

struct Frame
{
    double W=0;
    double H=0;
    double cx=0;
    double halfW=0;

    double s=0;         // y of the slider centre
    double q=0;         // 0..1, how far the halves have slid out
    double spread=0;    // px, widest half-gap of the V below the slider
    double refLen=1;    // px, length over which the V reaches its widest
    double extra=0;     // px, sideways shift of the halves
    double opacity=1;

    double sliderW=0;
    double sliderH=0;
    double tabW=0;
    double tabH=0;

    // Half-gap between the centre line and the inner edge at y: nothing above the slider,
    // a V that widens downwards below it.
    double gapAt(double y) const
    {
        if (y<=s)
        {
            return 0.0;
        }
        const double t=std::min(1.0,(y-s)/refLen);
        return spread*std::pow(t,0.8);
    }

    // Distance of the inner edge of a half from the centre line.
    double offsetAt(double y) const
    {
        return gapAt(y)+extra;
    }
};

Frame makeFrame(double W, double H, double u, int tapeWidth, double maxSpread)
{
    Frame f;
    f.W=W;
    f.H=H;
    f.cx=W*0.5;
    f.halfW=W*0.5;

    f.sliderW=std::max(24.0,2.0*tapeWidth);
    f.sliderH=f.sliderW*1.15;
    f.tabW=f.sliderW*0.5;
    f.tabH=f.sliderW*0.95;

    // The slider waits at the bottom edge and leaves above the top edge, pull tab included.
    const double sStart=H-f.sliderH*0.35;
    const double sEnd=-(f.sliderH*0.5+f.tabH+4.0);
    f.s=sStart+(sEnd-sStart)*easeInOutSine(u/SliderEnd);

    f.q=easeInOutSine((u-SlideStart)/(1.0-SlideStart));
    f.spread=std::max(0.0,maxSpread)*f.halfW*clamp01(u/SpreadRamp);
    f.refLen=std::max(1.0,H*0.9);
    f.extra=f.q*(f.halfW+tapeWidth+12.0);
    f.opacity=1.0-f.q*f.q;
    return f;
}

// Polyline along the inner edge of one half, shifted outwards (away from the centre) by shift px.
// side is -1 for the left half and +1 for the right one.
QPolygonF edgeLine(const Frame& f, const std::vector<double>& ys, int side, double shift)
{
    QPolygonF line;
    line.reserve(static_cast<int>(ys.size()));
    for (double y : ys)
    {
        line << QPointF(f.cx+side*(f.offsetAt(y)+shift),y);
    }
    return line;
}

QPolygonF reversed(const QPolygonF& poly)
{
    QPolygonF out;
    out.reserve(poly.size());
    for (int i=poly.size()-1;i>=0;--i)
    {
        out << poly.at(i);
    }
    return out;
}

} // anonymous namespace

//==========================================================================

class ZipperReveal_p
{
    public:

        enum class State : int
        {
            Idle,       // hidden
            Closed,     // closed zipper, the minimal closed time is not over yet or open() was not called
            Waiting,    // open() was called, waiting for the minimal closed time
            Opening     // animation is running
        };

        explicit ZipperReveal_p(QWidget* host)
            : host(host)
        {}

        QWidget* host;
        QWidget* badge=nullptr;
        QGraphicsOpacityEffect* badgeEffect=nullptr;
        int badgeBaseY=0;

        State state=State::Idle;
        double progress=0.0;
        QVariantAnimation* anim=nullptr;
        QTimer* holdTimer=nullptr;
        QElapsedTimer closedTimer;

        int openDurationMs=ZipperReveal::DefaultOpenDurationMs;
        int minClosedMs=ZipperReveal::DefaultMinClosedMs;
        int toothPitch=ZipperReveal::DefaultToothPitch;
        int tapeWidth=ZipperReveal::DefaultTapeWidth;
        double maxSpread=ZipperReveal::DefaultMaxSpread;
        double badgeTopRatio=ZipperReveal::DefaultBadgeTopRatio;
        int badgeMinTop=ZipperReveal::DefaultBadgeMinTop;
        ZipperReveal::Texture texture=ZipperReveal::DefaultTexture;
        ZipperReveal::Look look=ZipperReveal::DefaultLook;

        QColor fabricColor=QColor(0xC9,0xD3,0xDE);
        QColor fabricShadeColor=QColor(0xAE,0xBB,0xCB);
        QColor tapeColor=QColor(0x9A,0xA7,0xB6);
        QColor teethColor=QColor(0xE8,0xEC,0xF0);
        QColor sliderColor=QColor(0xD6,0xDB,0xE0);
        QColor stitchColor=QColor(0xF3,0xF6,0xF9);

        QBrush textureBrush;
        QString textureBrushKey;

        Frame currentFrame(const QWidget* w) const
        {
            return makeFrame(w->width(),w->height(),progress,tapeWidth,maxSpread);
        }

        void ensureTextureBrush(double dpr)
        {
            const auto key=QStringLiteral("%1|%2|%3|%4")
                               .arg(static_cast<int>(texture))
                               .arg(fabricColor.name(QColor::HexArgb))
                               .arg(fabricShadeColor.name(QColor::HexArgb))
                               .arg(static_cast<int>(std::lround(dpr*100.0)));
            if (key==textureBrushKey)
            {
                return;
            }
            textureBrushKey=key;

            // The tile is in device pixels; the brush transform maps it back to logical ones, so
            // that one tile pixel is one screen pixel on a high-DPI display too.
            textureBrush=QBrush(textureTile(texture,fabricColor,fabricShadeColor,dpr));
            textureBrush.setTransform(QTransform::fromScale(1.0/dpr,1.0/dpr));
        }

        void layoutBadge(ZipperReveal* self)
        {
            if (badge==nullptr)
            {
                return;
            }

            badge->ensurePolished();
            const int W=self->width();
            const int H=self->height();
            const int maxW=std::max(40,W-24);
            const QSize hint=badge->sizeHint();
            const int bw=std::min(hint.width(),maxW);
            const int bh=hint.height();

            badgeBaseY=std::max(badgeMinTop,static_cast<int>(H*badgeTopRatio));
            badge->resize(bw,bh);
            updateBadge(self);
        }

        // Position and transparency of the badge for the current progress: it stays while the
        // slider is below it and rises a little while fading out when the slider goes past.
        void updateBadge(ZipperReveal* self)
        {
            if (badge==nullptr)
            {
                return;
            }

            const auto f=currentFrame(self);
            const double top=badgeBaseY;
            const double height=std::max(1,badge->height());
            const double fade=clamp01((f.s-top)/height)*(1.0-f.q);
            const double shift=(1.0-fade)*10.0;

            badge->move((self->width()-badge->width())/2,static_cast<int>(std::lround(badgeBaseY-shift)));
            if (badgeEffect!=nullptr)
            {
                badgeEffect->setEnabled(fade<0.999);
                badgeEffect->setOpacity(fade);
            }
            badge->setVisible(fade>0.001 && state!=State::Idle);
        }

        void stopTimers()
        {
            holdTimer->stop();
            anim->stop();
        }
};

//--------------------------------------------------------------------------

ZipperReveal::ZipperReveal(QWidget* host)
    : QFrame(host),
      pimpl(std::make_unique<ZipperReveal_p>(host))
{
    Q_ASSERT(host!=nullptr);

    setObjectName("zipperReveal");
    setFocusPolicy(Qt::NoFocus);
    setAttribute(Qt::WA_NoSystemBackground);

    pimpl->anim=new QVariantAnimation(this);
    pimpl->anim->setStartValue(0.0);
    pimpl->anim->setEndValue(1.0);
    pimpl->anim->setEasingCurve(QEasingCurve::Linear);
    connect(
        pimpl->anim,
        &QVariantAnimation::valueChanged,
        this,
        [this](const QVariant& value)
        {
            if (pimpl->state!=ZipperReveal_p::State::Opening)
            {
                return;
            }
            pimpl->progress=value.toDouble();
            pimpl->updateBadge(this);
            update();
        }
    );
    connect(
        pimpl->anim,
        &QVariantAnimation::finished,
        this,
        [this]()
        {
            // dismiss()/showClosed() stop the animation too, and some Qt versions report that as
            // finished: only a run that is still the current one counts.
            if (pimpl->state!=ZipperReveal_p::State::Opening)
            {
                return;
            }
            pimpl->state=ZipperReveal_p::State::Idle;
            pimpl->progress=1.0;
            hide();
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
            if (pimpl->state==ZipperReveal_p::State::Waiting)
            {
                startOpening();
            }
        }
    );

    setGeometry(host->rect());
    host->installEventFilter(this);

    hide();
}

//--------------------------------------------------------------------------

ZipperReveal::~ZipperReveal()
{
}

//--------------------------------------------------------------------------

ZipperReveal* ZipperReveal::install(QWidget* host)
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

    overlay=new ZipperReveal(host);

    // Push QSS-supplied values (qproperty-*) into effect now: a widget that is not shown until
    // the first load never goes through Qt's show-triggered polish.
    Style::updateWidgetStyle(overlay);
    Style::repolishRecursive(overlay);
    overlay->ensurePolished();

    return overlay;
}

//--------------------------------------------------------------------------

ZipperReveal* ZipperReveal::find(QWidget* host)
{
    if (host==nullptr)
    {
        return nullptr;
    }
    return host->findChild<ZipperReveal*>(QString{},Qt::FindDirectChildrenOnly);
}

//--------------------------------------------------------------------------

QWidget* ZipperReveal::host() const noexcept
{
    return pimpl->host;
}

//--------------------------------------------------------------------------

void ZipperReveal::setBadge(QWidget* badge)
{
    if (pimpl->badge==badge)
    {
        return;
    }

    if (pimpl->badge!=nullptr)
    {
        pimpl->badge->hide();
        pimpl->badge->deleteLater();
        pimpl->badge=nullptr;
        pimpl->badgeEffect=nullptr;
    }

    if (badge==nullptr)
    {
        return;
    }

    pimpl->badge=badge;
    badge->setParent(this);
    pimpl->badgeEffect=new QGraphicsOpacityEffect(badge);
    pimpl->badgeEffect->setOpacity(1.0);
    pimpl->badgeEffect->setEnabled(false);
    badge->setGraphicsEffect(pimpl->badgeEffect);
    badge->setAttribute(Qt::WA_TransparentForMouseEvents,true);

    pimpl->layoutBadge(this);
}

//--------------------------------------------------------------------------

QWidget* ZipperReveal::badge() const noexcept
{
    return pimpl->badge;
}

//--------------------------------------------------------------------------

void ZipperReveal::showClosed()
{
    pimpl->stopTimers();

    setGeometry(pimpl->host->rect());
    pimpl->state=ZipperReveal_p::State::Closed;
    pimpl->progress=0.0;
    setAttribute(Qt::WA_TransparentForMouseEvents,false);

    pimpl->layoutBadge(this);
    pimpl->closedTimer.start();

    raise();
    show();
    update();
}

//--------------------------------------------------------------------------

void ZipperReveal::open()
{
    if (pimpl->state!=ZipperReveal_p::State::Closed)
    {
        // Idle: nothing to open; Waiting/Opening: already on the way.
        return;
    }

    const qint64 remaining=static_cast<qint64>(pimpl->minClosedMs)-pimpl->closedTimer.elapsed();
    if (remaining>0)
    {
        pimpl->state=ZipperReveal_p::State::Waiting;
        pimpl->holdTimer->start(static_cast<int>(remaining));
        return;
    }

    startOpening();
}

//--------------------------------------------------------------------------

void ZipperReveal::startOpening()
{
    if (pimpl->openDurationMs<=0)
    {
        pimpl->state=ZipperReveal_p::State::Idle;
        pimpl->progress=1.0;
        hide();
        emit opening();
        emit finished();
        return;
    }

    pimpl->state=ZipperReveal_p::State::Opening;
    setAttribute(Qt::WA_TransparentForMouseEvents,true);
    emit opening();
    if (pimpl->state!=ZipperReveal_p::State::Opening)
    {
        // a slot of opening() called dismiss() or showClosed()
        return;
    }
    pimpl->anim->setDuration(pimpl->openDurationMs);
    pimpl->anim->start();
}

//--------------------------------------------------------------------------

void ZipperReveal::dismiss()
{
    // The state goes first: stop() of the animation may report finished() in some Qt versions.
    pimpl->state=ZipperReveal_p::State::Idle;
    pimpl->stopTimers();
    hide();
}

//--------------------------------------------------------------------------

bool ZipperReveal::isActive() const noexcept
{
    return pimpl->state!=ZipperReveal_p::State::Idle;
}

//--------------------------------------------------------------------------

bool ZipperReveal::isOpening() const noexcept
{
    return pimpl->state==ZipperReveal_p::State::Opening;
}

//--------------------------------------------------------------------------

int ZipperReveal::openDurationMs() const noexcept
{
    return pimpl->openDurationMs;
}

void ZipperReveal::setOpenDurationMs(int value)
{
    pimpl->openDurationMs=std::max(0,value);
}

//--------------------------------------------------------------------------

int ZipperReveal::minClosedMs() const noexcept
{
    return pimpl->minClosedMs;
}

void ZipperReveal::setMinClosedMs(int value)
{
    pimpl->minClosedMs=std::max(0,value);
}

//--------------------------------------------------------------------------

int ZipperReveal::toothPitch() const noexcept
{
    return pimpl->toothPitch;
}

void ZipperReveal::setToothPitch(int value)
{
    pimpl->toothPitch=std::max(4,value);
    update();
}

//--------------------------------------------------------------------------

int ZipperReveal::tapeWidth() const noexcept
{
    return pimpl->tapeWidth;
}

void ZipperReveal::setTapeWidth(int value)
{
    pimpl->tapeWidth=std::max(4,value);
    update();
}

//--------------------------------------------------------------------------

double ZipperReveal::maxSpread() const noexcept
{
    return pimpl->maxSpread;
}

void ZipperReveal::setMaxSpread(double value)
{
    pimpl->maxSpread=std::max(0.0,value);
    update();
}

//--------------------------------------------------------------------------

double ZipperReveal::badgeTopRatio() const noexcept
{
    return pimpl->badgeTopRatio;
}

void ZipperReveal::setBadgeTopRatio(double value)
{
    pimpl->badgeTopRatio=clamp01(value);
    pimpl->layoutBadge(this);
}

//--------------------------------------------------------------------------

int ZipperReveal::badgeMinTop() const noexcept
{
    return pimpl->badgeMinTop;
}

void ZipperReveal::setBadgeMinTop(int value)
{
    pimpl->badgeMinTop=std::max(0,value);
    pimpl->layoutBadge(this);
}

//--------------------------------------------------------------------------

ZipperReveal::Texture ZipperReveal::textureValue() const noexcept
{
    return pimpl->texture;
}

void ZipperReveal::setTextureValue(Texture value)
{
    pimpl->texture=value;
    update();
}

//--------------------------------------------------------------------------

QString ZipperReveal::textureName() const
{
    switch (pimpl->texture)
    {
        case (Texture::Grid): return QStringLiteral("grid");
        case (Texture::Canvas): return QStringLiteral("canvas");
        case (Texture::Denim): return QStringLiteral("denim");
        case (Texture::Leather): return QStringLiteral("leather");
        case (Texture::Felt): return QStringLiteral("felt");
        case (Texture::Plain): return QStringLiteral("plain");
    }
    return QStringLiteral("grid");
}

void ZipperReveal::setTextureName(const QString& name)
{
    const auto n=name.trimmed().toLower();
    if (n==QLatin1String("grid"))
    {
        setTextureValue(Texture::Grid);
    }
    else if (n==QLatin1String("canvas"))
    {
        setTextureValue(Texture::Canvas);
    }
    else if (n==QLatin1String("denim"))
    {
        setTextureValue(Texture::Denim);
    }
    else if (n==QLatin1String("leather"))
    {
        setTextureValue(Texture::Leather);
    }
    else if (n==QLatin1String("felt"))
    {
        setTextureValue(Texture::Felt);
    }
    else if (n==QLatin1String("plain"))
    {
        setTextureValue(Texture::Plain);
    }
}

//--------------------------------------------------------------------------

ZipperReveal::Look ZipperReveal::lookValue() const noexcept
{
    return pimpl->look;
}

void ZipperReveal::setLookValue(Look value)
{
    pimpl->look=value;
    update();
}

//--------------------------------------------------------------------------

QString ZipperReveal::lookName() const
{
    switch (pimpl->look)
    {
        case (Look::Data): return QStringLiteral("data");
        case (Look::Classic): return QStringLiteral("classic");
    }
    return QStringLiteral("data");
}

void ZipperReveal::setLookName(const QString& name)
{
    const auto n=name.trimmed().toLower();
    if (n==QLatin1String("data"))
    {
        setLookValue(Look::Data);
    }
    else if (n==QLatin1String("classic"))
    {
        setLookValue(Look::Classic);
    }
}

//--------------------------------------------------------------------------

QColor ZipperReveal::fabricColor() const
{
    return pimpl->fabricColor;
}

void ZipperReveal::setFabricColor(const QColor& color)
{
    pimpl->fabricColor=color;
    update();
}

//--------------------------------------------------------------------------

QColor ZipperReveal::fabricShadeColor() const
{
    return pimpl->fabricShadeColor;
}

void ZipperReveal::setFabricShadeColor(const QColor& color)
{
    pimpl->fabricShadeColor=color;
    update();
}

//--------------------------------------------------------------------------

QColor ZipperReveal::tapeColor() const
{
    return pimpl->tapeColor;
}

void ZipperReveal::setTapeColor(const QColor& color)
{
    pimpl->tapeColor=color;
    update();
}

//--------------------------------------------------------------------------

QColor ZipperReveal::teethColor() const
{
    return pimpl->teethColor;
}

void ZipperReveal::setTeethColor(const QColor& color)
{
    pimpl->teethColor=color;
    update();
}

//--------------------------------------------------------------------------

QColor ZipperReveal::sliderColor() const
{
    return pimpl->sliderColor;
}

void ZipperReveal::setSliderColor(const QColor& color)
{
    pimpl->sliderColor=color;
    update();
}

//--------------------------------------------------------------------------

QColor ZipperReveal::stitchColor() const
{
    return pimpl->stitchColor;
}

void ZipperReveal::setStitchColor(const QColor& color)
{
    pimpl->stitchColor=color;
    update();
}

//--------------------------------------------------------------------------

void ZipperReveal::resizeEvent(QResizeEvent* event)
{
    QFrame::resizeEvent(event);
    pimpl->layoutBadge(this);
}

//--------------------------------------------------------------------------

bool ZipperReveal::eventFilter(QObject* watched, QEvent* event)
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
            // Keep the overlay last in the host's child list, i.e. on top, even if the host adds
            // children after install().
            if (pimpl->state!=ZipperReveal_p::State::Idle)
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

void ZipperReveal::mousePressEvent(QMouseEvent* event)
{
    event->accept();
}

void ZipperReveal::mouseReleaseEvent(QMouseEvent* event)
{
    event->accept();
}

void ZipperReveal::mouseDoubleClickEvent(QMouseEvent* event)
{
    event->accept();
}

void ZipperReveal::mouseMoveEvent(QMouseEvent* event)
{
    event->accept();
}

void ZipperReveal::wheelEvent(QWheelEvent* event)
{
    event->accept();
}

//--------------------------------------------------------------------------

namespace {

// Everything one frame of either look is drawn from.
struct PaintInput
{
    const ZipperReveal_p* p=nullptr;
    Frame f;
    double W=0;
    double H=0;
    std::vector<double> ys;
    QPolygonF leftEdge;
    QPolygonF rightEdge;
};

// The polygon of one half: from the outer border of the overlay to the inner edge.
QPolygonF halfPolygon(const PaintInput& in, int side)
{
    const QPolygonF& edge=(side<0) ? in.leftEdge : in.rightEdge;
    QPolygonF halfPoly;
    halfPoly.reserve(edge.size()+2);
    const double outerX=(side<0) ? -2.0 : in.W+2.0;
    halfPoly << QPointF(outerX,edge.first().y());
    for (const auto& p : edge)
    {
        halfPoly << p;
    }
    halfPoly << QPointF(outerX,edge.last().y());
    return halfPoly;
}

// The tape: a strip between the inner edge and the same edge shifted outwards.
QPolygonF tapePolygon(const PaintInput& in, int side, double tape)
{
    QPolygonF tapePoly=(side<0) ? in.leftEdge : in.rightEdge;
    const auto outer=reversed(edgeLine(in.f,in.ys,side,tape));
    for (const auto& p : outer)
    {
        tapePoly << p;
    }
    return tapePoly;
}

// Calls fn(index, y, angle) for every tooth of one side, the right side half a pitch lower so that
// the two chains interlock. index counts the teeth of the side from the top, angle is the rotation
// in degrees that lays a tooth along the edge.
template <typename FnT>
void forEachTooth(const PaintInput& in, int side, double pitch, FnT&& fn)
{
    const double phase=(side<0) ? 0.0 : pitch*0.5;
    int index=0;
    for (double y=-pitch+phase;y<in.H+pitch;y+=pitch,++index)
    {
        const double dxdy=(in.f.offsetAt(y+1.0)-in.f.offsetAt(y-1.0))*0.5*side;
        fn(index,y,-std::atan(dxdy)*180.0/Pi);
    }
}

//--------------------------------------------------------------------------

// The zipper of a garment: shaded fabric, a stitched tape, metal teeth, a slider with a pull tab.
void paintClassicLook(QPainter& painter, const PaintInput& in, const QBrush& texture)
{
    const auto* p=in.p;
    const auto& f=in.f;
    const double tape=p->tapeWidth;
    const double pitch=p->toothPitch;
    const double toothW=std::max(4.0,tape*0.55);
    const double toothH=pitch*0.46;

    // 1. Shadow the halves throw into the opening. It is drawn first and the halves paint over
    //    their own side of it, so only the part that falls on the page content stays visible.
    {
        painter.setBrush(Qt::NoBrush);
        const double widths[]={24.0,14.0,7.0};
        for (double w : widths)
        {
            QPen pen(QColor(0,0,0,22),w,Qt::SolidLine,Qt::FlatCap,Qt::RoundJoin);
            painter.setPen(pen);
            painter.drawPolyline(in.leftEdge);
            painter.drawPolyline(in.rightEdge);
        }
    }

    // 2. The halves: fabric, soft shading along the edge, tape with a stitch, teeth.
    for (int side : {-1,+1})
    {
        const QPolygonF halfPoly=halfPolygon(in,side);

        painter.setPen(Qt::NoPen);
        painter.setBrush(texture);
        painter.drawPolygon(halfPoly);

        // shading: wide faint strokes along the tape, clipped to the half
        {
            painter.save();
            QPainterPath clip;
            clip.addPolygon(halfPoly);
            clip.closeSubpath();
            painter.setClipPath(clip);
            painter.setBrush(Qt::NoBrush);

            const auto shadeLine=edgeLine(f,in.ys,side,tape);
            const double widths[]={30.0,20.0,10.0};
            for (double w : widths)
            {
                painter.setPen(QPen(QColor(0,0,0,12),w,Qt::SolidLine,Qt::FlatCap,Qt::RoundJoin));
                painter.drawPolyline(shadeLine);
            }
            painter.restore();
        }

        // tape with a dashed stitch
        {
            painter.setPen(Qt::NoPen);
            painter.setBrush(p->tapeColor);
            painter.drawPolygon(tapePolygon(in,side,tape));

            QPen stitch(p->stitchColor);
            stitch.setWidthF(1.0);
            stitch.setStyle(Qt::CustomDashLine);
            stitch.setDashPattern({2.5,2.5});
            painter.setPen(stitch);
            painter.setBrush(Qt::NoBrush);
            painter.drawPolyline(edgeLine(f,in.ys,side,tape*0.58));
        }

        // metal teeth
        painter.setPen(QPen(p->teethColor.darker(140),0.8));
        painter.setBrush(p->teethColor);
        forEachTooth(in,side,pitch,[&](int, double y, double angle)
        {
            painter.save();
            painter.translate(f.cx+side*f.offsetAt(y),y);
            painter.rotate(angle);
            const QRectF r=(side<0)
                                 ? QRectF(-toothW,-toothH*0.5,toothW*1.3,toothH)
                                 : QRectF(-toothW*0.3,-toothH*0.5,toothW*1.3,toothH);
            painter.drawRoundedRect(r,toothH*0.3,toothH*0.3);
            painter.restore();
        });
    }

    // 3. Slider with its pull tab, only while it is in the picture.
    if (f.s+f.sliderH*0.5+f.tabH>0.0 && f.s-f.sliderH*0.5<in.H)
    {
        const QColor base=p->sliderColor;
        const QRectF body(f.cx-f.sliderW*0.5,f.s-f.sliderH*0.5,f.sliderW,f.sliderH);

        // pull tab hangs below the slider and has a hole
        {
            QRectF tabRect(f.cx-f.tabW*0.5,f.s+f.sliderH*0.3,f.tabW,f.tabH);
            QPainterPath tab;
            tab.addRoundedRect(tabRect,f.tabW*0.45,f.tabW*0.45);
            QPainterPath hole;
            const double holeR=f.tabW*0.22;
            hole.addEllipse(QPointF(f.cx,tabRect.top()+f.tabW*0.6),holeR,holeR);
            tab=tab.subtracted(hole);

            painter.setPen(QPen(base.darker(160),1.0));
            painter.setBrush(base.darker(115));
            painter.drawPath(tab);
        }

        // soft drop shadow of the body
        painter.setPen(Qt::NoPen);
        painter.setBrush(QColor(0,0,0,50));
        painter.drawRoundedRect(body.translated(1.5,2.5),f.sliderW*0.28,f.sliderW*0.28);

        QLinearGradient grad(body.topLeft(),body.bottomLeft());
        grad.setColorAt(0.0,base.lighter(125));
        grad.setColorAt(0.5,base);
        grad.setColorAt(1.0,base.darker(120));
        painter.setPen(QPen(base.darker(150),1.0));
        painter.setBrush(grad);
        painter.drawRoundedRect(body,f.sliderW*0.28,f.sliderW*0.28);

        // the channel the chains run through
        painter.setPen(Qt::NoPen);
        painter.setBrush(QColor(0,0,0,70));
        painter.drawRoundedRect(QRectF(f.cx-1.2,body.top()+f.sliderH*0.2,2.4,f.sliderH*0.6),1.2,1.2);
    }
}

//--------------------------------------------------------------------------

QColor withAlpha(QColor c, int alpha)
{
    c.setAlpha(alpha);
    return c;
}

// The data look: flat, no gradients. The halves are a technical grid, the tape a plain strip with
// a solid trace line, the teeth are bits of two lengths (a fixed pseudo-random pattern, so it does
// not flicker), the closed part of the seam glows faintly, and the slider is a flat padlock.
void paintDataLook(QPainter& painter, const PaintInput& in, const QBrush& texture)
{
    const auto* p=in.p;
    const auto& f=in.f;
    const double tape=p->tapeWidth;
    const double pitch=p->toothPitch;
    const double bitH=std::max(1.5,pitch*0.42);
    const double longBit=std::max(4.0,tape*0.95);
    const double shortBit=std::max(2.5,tape*0.5);
    const double overlap=std::min(2.0,longBit*0.25);

    // 1. A light shadow into the opening, only to separate the halves from the page.
    {
        painter.setBrush(Qt::NoBrush);
        const double widths[]={12.0,5.0};
        for (double w : widths)
        {
            painter.setPen(QPen(QColor(0,0,0,18),w,Qt::SolidLine,Qt::FlatCap,Qt::RoundJoin));
            painter.drawPolyline(in.leftEdge);
            painter.drawPolyline(in.rightEdge);
        }
    }

    // 2. The halves, their tape and its trace line, then the bits.
    for (int side : {-1,+1})
    {
        painter.setPen(Qt::NoPen);
        painter.setBrush(texture);
        painter.drawPolygon(halfPolygon(in,side));

        painter.setBrush(p->tapeColor);
        painter.drawPolygon(tapePolygon(in,side,tape));

        if (p->stitchColor.isValid() && p->stitchColor.alpha()!=0)
        {
            QPen trace(p->stitchColor);
            trace.setWidthF(1.0);
            painter.setPen(trace);
            painter.setBrush(Qt::NoBrush);
            painter.drawPolyline(edgeLine(f,in.ys,side,tape+0.5));
        }

        painter.setPen(Qt::NoPen);
        const QColor oneColor=p->teethColor;
        const QColor zeroColor=withAlpha(p->teethColor,p->teethColor.alpha()*55/100);
        forEachTooth(in,side,pitch,[&](int index, double y, double angle)
        {
            const bool one=hash01(index,side<0 ? 1 : 2,7)>0.45;
            const double len=one ? longBit : shortBit;
            painter.save();
            painter.translate(f.cx+side*f.offsetAt(y),y);
            painter.rotate(angle);
            const QRectF r=(side<0)
                                 ? QRectF(-len,-bitH*0.5,len+overlap,bitH)
                                 : QRectF(-overlap,-bitH*0.5,len+overlap,bitH);
            painter.setBrush(one ? oneColor : zeroColor);
            painter.drawRoundedRect(r,0.8,0.8);
            painter.restore();
        });
    }

    // 3. The glow of the closed seam, above the slider, fading out with the halves.
    if (f.s>0.0)
    {
        const double bottom=std::min(f.s,in.H);
        const QLineF seam(QPointF(f.cx,0.0),QPointF(f.cx,bottom));
        painter.setBrush(Qt::NoBrush);
        painter.setPen(QPen(withAlpha(p->teethColor,28),longBit*2.2,Qt::SolidLine,Qt::FlatCap));
        painter.drawLine(seam);
        painter.setPen(QPen(withAlpha(p->teethColor,70),1.2,Qt::SolidLine,Qt::FlatCap));
        painter.drawLine(seam);
    }

    // 4. The slider: a flat padlock, the shackle up, the way it moves.
    const double bodyW=f.sliderW;
    const double bodyH=f.sliderW*0.82;
    const double shackleW=bodyW*0.62;
    const double shackleH=bodyW*0.58;
    const double shackleT=std::max(2.0,bodyW*0.15);
    if (f.s+bodyH*0.5>0.0 && f.s-bodyH*0.5-shackleH<in.H)
    {
        const QColor base=p->sliderColor;
        const QRectF body(f.cx-bodyW*0.5,f.s-bodyH*0.5,bodyW,bodyH);

        // shackle: an arch standing on the body
        {
            const double r=shackleW*0.5;
            const double top=body.top()-shackleH;
            QPainterPath arch;
            arch.moveTo(f.cx-r,body.top()+1.0);
            arch.lineTo(f.cx-r,top+r);
            arch.arcTo(QRectF(f.cx-r,top,shackleW,shackleW),180.0,-180.0);
            arch.lineTo(f.cx+r,body.top()+1.0);
            painter.setBrush(Qt::NoBrush);
            painter.setPen(QPen(base,shackleT,Qt::SolidLine,Qt::FlatCap,Qt::RoundJoin));
            painter.drawPath(arch);
        }

        // body with a keyhole cut through it, so the seam shows in the hole
        {
            QPainterPath shape;
            shape.addRoundedRect(body,bodyW*0.18,bodyW*0.18);
            // the round part and the slot overlap: unite them first, with the default odd-even fill
            // of one path the overlap would count as outside and stay filled
            const double holeR=bodyW*0.11;
            const QPointF holeC(f.cx,body.top()+bodyH*0.42);
            QPainterPath round;
            round.addEllipse(holeC,holeR,holeR);
            QPainterPath slot;
            slot.addRoundedRect(QRectF(f.cx-holeR*0.45,holeC.y(),holeR*0.9,bodyH*0.28),holeR*0.3,holeR*0.3);
            shape=shape.subtracted(round.united(slot));
            painter.setPen(Qt::NoPen);
            painter.setBrush(base);
            painter.drawPath(shape);
        }
    }
}

} // anonymous namespace

//--------------------------------------------------------------------------

void ZipperReveal::paintEvent(QPaintEvent*)
{
    if (pimpl->state==ZipperReveal_p::State::Idle)
    {
        return;
    }

    PaintInput in;
    in.p=pimpl.get();
    in.W=width();
    in.H=height();
    if (in.W<=0 || in.H<=0)
    {
        return;
    }

    in.f=pimpl->currentFrame(this);
    if (in.f.opacity<=0.0)
    {
        return;
    }

    const double dpr=devicePixelRatioF();
    pimpl->ensureTextureBrush(dpr);

    // y samples of the edges
    in.ys.reserve(static_cast<size_t>(in.H/SampleStep)+4);
    for (double y=-2.0;y<in.H+2.0;y+=SampleStep)
    {
        in.ys.push_back(y);
    }
    in.ys.push_back(in.H+2.0);
    in.leftEdge=edgeLine(in.f,in.ys,-1,0.0);
    in.rightEdge=edgeLine(in.f,in.ys,+1,0.0);

    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing,true);
    painter.setOpacity(in.f.opacity);

    if (pimpl->look==Look::Classic)
    {
        paintClassicLook(painter,in,pimpl->textureBrush);
    }
    else
    {
        paintDataLook(painter,in,pimpl->textureBrush);
    }
}

//--------------------------------------------------------------------------

} // namespace uise
