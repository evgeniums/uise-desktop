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

/** @file uise/desktop/filedropoverlay.cpp
*
*  Defines FileDropOverlay.
*
*/

/****************************************************************************/

#include <QMimeData>
#include <QDragEnterEvent>
#include <QDragMoveEvent>
#include <QDragLeaveEvent>
#include <QDropEvent>
#include <QShortcut>
#include <QTimer>
#include <QCursor>
#include <QEvent>

#include <uise/desktop/style.hpp>
#include <uise/desktop/utils/layout.hpp>
#include <uise/desktop/utils/mimedatautils.hpp>
#include <uise/desktop/utils/folderupload.hpp>
#include <uise/desktop/roundedimage.hpp>
#include <uise/desktop/label.hpp>
#include <uise/desktop/filedropoverlay.hpp>

// Written as the literal namespace, not the UISE_DESKTOP_NAMESPACE_BEGIN macro: lupdate cannot expand a macro-opened
// namespace, so it records tr() calls in this file under an unqualified context that does not
// match what moc (a real preprocessor) resolves at runtime -- translations for every string here
// would silently stay in English. Do not revert to the macro form. See task-localization-framework.md.
namespace uise {

namespace {

std::shared_ptr<SvgIcon> fileDropOverlayIcon(const QString& alias, QWidget* context)
{
    return Style::instance().svgIconLocator().icon(QString("FileDropOverlay::%1").arg(alias),context);
}

}

//==========================================================================

class FileDropOverlay_p
{
    public:

        QWidget* host=nullptr;

        bool autoShow=FileDropOverlay::DefaultAutoShow;
        bool imagesPanelAllowed=FileDropOverlay::DefaultImagesPanelAllowed;
        bool active=false;
        bool hasImages=false;
        FileDropOverlay::Panel hoveredPanel=FileDropOverlay::Panel::None;
        int leaveWatchdogIntervalMs=FileDropOverlay::DefaultLeaveWatchdogIntervalMs;
        Qt::Orientation panelOrientation=FileDropOverlay::DefaultPanelOrientation;
        FileDropOverlay::ImagesMode imagesMode=FileDropOverlay::DefaultImagesMode;
        QString blockedDragSourceTag;

        bool folderPanelsAllowed=false;
        int folderFilesMaxCount=0;
        FileDropOverlay::FolderMode folderMode=FileDropOverlay::FolderMode::None;

        QFrame* documentsPanel=nullptr;
        RoundedImage* documentsIcon=nullptr;
        Label* documentsCaptionLabel=nullptr;
        Label* documentsSubtitleLabel=nullptr;

        QFrame* imagesPanel=nullptr;
        RoundedImage* imagesIcon=nullptr;
        Label* imagesCaptionLabel=nullptr;
        Label* imagesSubtitleLabel=nullptr;

        QFrame* photosPanel=nullptr;
        RoundedImage* photosIcon=nullptr;
        Label* photosCaptionLabel=nullptr;
        Label* photosSubtitleLabel=nullptr;

        QString singleCaption;
        QString singleSubtitle;
        QString documentsCaption;
        QString documentsSubtitle;
        QString imagesCaption;
        QString imagesSubtitle;
        QString normalImagesCaption;
        QString normalImagesSubtitle;
        QString photosCaption;
        QString photosSubtitle;
        QString folderFilesCaption;
        QString folderFilesSubtitle;
        QString folderArchiveCaption;
        QString folderArchiveSubtitle;

        std::shared_ptr<SvgIcon> svgFolderFilesIcon;
        std::shared_ptr<SvgIcon> svgArchiveIcon;
        std::shared_ptr<SvgIcon> svgUploadIcon;
        std::shared_ptr<SvgIcon> svgDocumentsIcon;
        std::shared_ptr<SvgIcon> svgImagesIcon;
        std::shared_ptr<SvgIcon> svgPhotosIcon;

        QShortcut* escShortcut=nullptr;
        QTimer* leaveWatchdog=nullptr;
};

//==========================================================================

namespace {

// Same idiom as IconTextButton::setHovered() -- a dynamic property set on a container does not
// invalidate the cached style evaluation of its own children, so each widget that needs to
// react to the hover state carries and is repolished with its own copy of the property, rather
// than being matched through an ancestor attribute selector.
void applyPanelHovered(QFrame* panel, RoundedImage* icon, Label* caption, Label* subtitle, bool hovered)
{
    if (panel==nullptr)
    {
        return;
    }

    panel->setProperty("hovered",hovered);
    caption->setProperty("hovered",hovered);
    subtitle->setProperty("hovered",hovered);
    Style::updateWidgetStyle(panel);
    Style::updateWidgetStyle(caption);
    Style::updateWidgetStyle(subtitle);
    icon->setParentHovered(hovered);
}

}

//==========================================================================

FileDropOverlay::FileDropOverlay(QWidget* host)
    : QFrame(host),
      pimpl(std::make_unique<FileDropOverlay_p>())
{
    Q_ASSERT(host!=nullptr);

    pimpl->host=host;

    setObjectName("fileDropOverlay");

    // Deliberately NOT WA_TransparentForMouseEvents, unlike RippleOverlay -- see the class docs:
    // QWidgetPrivate::childAtRecursiveHelper() skips transparent-for-mouse children when Qt
    // resolves a drag target, so a transparent overlay could never become that target and
    // per-panel hover would be impossible.
    setAcceptDrops(true);
    setFocusPolicy(Qt::NoFocus);

    pimpl->singleCaption=tr("Drop files here to send as documents");
    pimpl->documentsCaption=tr("Send as documents");
    pimpl->documentsSubtitle=tr("Original files, no compression");
    pimpl->imagesCaption=tr("Send as images");
    pimpl->imagesSubtitle=tr("Full quality, larger size");
    pimpl->normalImagesCaption=tr("Send as images");
    pimpl->normalImagesSubtitle=tr("Adaptive quality, faster delivery");
    pimpl->photosCaption=tr("Send as photos");
    pimpl->photosSubtitle=tr("Adaptive quality, faster delivery");
    pimpl->folderFilesCaption=tr("Send as files");
    pimpl->folderFilesSubtitle=tr("The files of the folder, one by one");
    pimpl->folderArchiveCaption=tr("Send as archive");
    pimpl->folderArchiveSubtitle=tr("The folder compressed into a .zip file");

    // Panel widgets are built here as plain children of `this`, deliberately NOT added to any
    // layout yet -- rebuildPanelsLayout() (called just below, and again from
    // setPanelOrientation()/setImagesMode()) is the single place a QBoxLayout is created and all
    // three panels are added to it, so switching orientation or mode later is just "delete the
    // old layout, build a new one, re-add the same three widgets" rather than duplicating this
    // construction.
    auto buildPanel=[this](const QString& objName) -> QFrame*
    {
        auto* panel=new QFrame(this);
        panel->setObjectName(objName);
        auto* panelLayout=Layout::vertical(panel);
        panelLayout->setAlignment(Qt::AlignCenter);

        auto* icon=new RoundedImage(panel);
        icon->setObjectName("panelIcon");
        panelLayout->addWidget(icon,0,Qt::AlignHCenter);

        auto* caption=new Label(panel);
        caption->setObjectName("panelCaption");
        caption->setAlignment(Qt::AlignCenter);
        caption->setWordWrap(true);
        panelLayout->addWidget(caption);

        auto* subtitle=new Label(panel);
        subtitle->setObjectName("panelSubtitle");
        subtitle->setAlignment(Qt::AlignCenter);
        subtitle->setWordWrap(true);
        panelLayout->addWidget(subtitle);

        return panel;
    };

    pimpl->documentsPanel=buildPanel(QStringLiteral("documentsPanel"));
    pimpl->documentsIcon=pimpl->documentsPanel->findChild<RoundedImage*>(QStringLiteral("panelIcon"));
    pimpl->documentsCaptionLabel=pimpl->documentsPanel->findChild<Label*>(QStringLiteral("panelCaption"));
    pimpl->documentsSubtitleLabel=pimpl->documentsPanel->findChild<Label*>(QStringLiteral("panelSubtitle"));

    pimpl->imagesPanel=buildPanel(QStringLiteral("imagesPanel"));
    pimpl->imagesIcon=pimpl->imagesPanel->findChild<RoundedImage*>(QStringLiteral("panelIcon"));
    pimpl->imagesCaptionLabel=pimpl->imagesPanel->findChild<Label*>(QStringLiteral("panelCaption"));
    pimpl->imagesSubtitleLabel=pimpl->imagesPanel->findChild<Label*>(QStringLiteral("panelSubtitle"));
    pimpl->imagesPanel->setVisible(false);

    pimpl->photosPanel=buildPanel(QStringLiteral("photosPanel"));
    pimpl->photosIcon=pimpl->photosPanel->findChild<RoundedImage*>(QStringLiteral("panelIcon"));
    pimpl->photosCaptionLabel=pimpl->photosPanel->findChild<Label*>(QStringLiteral("panelCaption"));
    pimpl->photosSubtitleLabel=pimpl->photosPanel->findChild<Label*>(QStringLiteral("panelSubtitle"));
    pimpl->photosPanel->setVisible(false);

    rebuildPanelsLayout();
    updateIcons();
    updatePanels();

    pimpl->escShortcut=new QShortcut(Qt::Key_Escape,this);
    pimpl->escShortcut->setContext(Qt::WindowShortcut);
    pimpl->escShortcut->setEnabled(false);
    connect(pimpl->escShortcut,&QShortcut::activated,this,&FileDropOverlay::dismiss);

    pimpl->leaveWatchdog=new QTimer(this);
    connect(pimpl->leaveWatchdog,&QTimer::timeout,this,&FileDropOverlay::checkPointerLeft);

    updateGeometryFromHost();
    host->installEventFilter(this);

    hide();
}

//--------------------------------------------------------------------------

FileDropOverlay::~FileDropOverlay()
{
}

//--------------------------------------------------------------------------

FileDropOverlay* FileDropOverlay::install(QWidget* host)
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

    overlay=new FileDropOverlay(host);

    // Push QSS-supplied values (qproperty-leaveWatchdogIntervalMs, panel geometry/colours) into
    // effect now, same idiom as RippleOverlay::install()/LoadControl's hidden #sample frame:
    // a widget that is never shown until the first drag never goes through Qt's normal
    // show-triggered polish on its own.
    Style::updateWidgetStyle(overlay);
    Style::repolishRecursive(overlay);
    overlay->ensurePolished();

    return overlay;
}

//--------------------------------------------------------------------------

FileDropOverlay* FileDropOverlay::find(QWidget* host)
{
    if (host==nullptr)
    {
        return nullptr;
    }
    return host->findChild<FileDropOverlay*>(QString{},Qt::FindDirectChildrenOnly);
}

//--------------------------------------------------------------------------

QWidget* FileDropOverlay::host() const noexcept
{
    return pimpl->host;
}

//--------------------------------------------------------------------------

void FileDropOverlay::setAutoShow(bool enable) noexcept
{
    pimpl->autoShow=enable;
}

//--------------------------------------------------------------------------

bool FileDropOverlay::isAutoShow() const noexcept
{
    return pimpl->autoShow;
}

//--------------------------------------------------------------------------

void FileDropOverlay::setImagesPanelAllowed(bool enable)
{
    pimpl->imagesPanelAllowed=enable;
    if (pimpl->active)
    {
        pimpl->hasImages=pimpl->hasImages && enable;
        updatePanels();
    }
}

//--------------------------------------------------------------------------

bool FileDropOverlay::isImagesPanelAllowed() const noexcept
{
    return pimpl->imagesPanelAllowed;
}

//--------------------------------------------------------------------------

void FileDropOverlay::setBlockedDragSourceTag(const QString& tag)
{
    pimpl->blockedDragSourceTag=tag;
}

//--------------------------------------------------------------------------

const QString& FileDropOverlay::blockedDragSourceTag() const noexcept
{
    return pimpl->blockedDragSourceTag;
}

//--------------------------------------------------------------------------

bool FileDropOverlay::isBlockedSource(const QMimeData* mimeData) const
{
    return !pimpl->blockedDragSourceTag.isEmpty()
        && mimeDataDragSourceTag(mimeData)==pimpl->blockedDragSourceTag;
}

//--------------------------------------------------------------------------

void FileDropOverlay::setFolderPanelsAllowed(bool enable) noexcept
{
    pimpl->folderPanelsAllowed=enable;
}

bool FileDropOverlay::isFolderPanelsAllowed() const noexcept
{
    return pimpl->folderPanelsAllowed;
}

void FileDropOverlay::setFolderFilesMaxCount(int count) noexcept
{
    pimpl->folderFilesMaxCount=count;
}

int FileDropOverlay::folderFilesMaxCount() const noexcept
{
    return pimpl->folderFilesMaxCount;
}

FileDropOverlay::FolderMode FileDropOverlay::folderMode() const noexcept
{
    return pimpl->active ? pimpl->folderMode : FolderMode::None;
}

//--------------------------------------------------------------------------

void FileDropOverlay::setImagesMode(ImagesMode mode)
{
    if (pimpl->imagesMode==mode)
    {
        return;
    }
    pimpl->imagesMode=mode;
    rebuildPanelsLayout();
    if (pimpl->active)
    {
        // The previously hovered panel may no longer be part of the pair -- clear its "hovered"
        // property before recomputing text/visibility, same order as showForMimeData().
        setHoveredPanel(Panel::None);
        updatePanels();
    }
}

FileDropOverlay::ImagesMode FileDropOverlay::imagesMode() const noexcept
{
    return pimpl->imagesMode;
}

void FileDropOverlay::setImagesModeName(const QString& name)
{
    setImagesMode(
        name.compare(QStringLiteral("full-normal"),Qt::CaseInsensitive)==0 ? ImagesMode::FullAndNormal : ImagesMode::DocumentsAndNormal
    );
}

QString FileDropOverlay::imagesModeName() const
{
    return pimpl->imagesMode==ImagesMode::FullAndNormal ? QStringLiteral("full-normal") : QStringLiteral("documents-normal");
}

//--------------------------------------------------------------------------

void FileDropOverlay::setPanelOrientation(Qt::Orientation orientation)
{
    if (pimpl->panelOrientation==orientation)
    {
        return;
    }
    pimpl->panelOrientation=orientation;
    rebuildPanelsLayout();
}

Qt::Orientation FileDropOverlay::panelOrientation() const noexcept
{
    return pimpl->panelOrientation;
}

void FileDropOverlay::setPanelOrientationName(const QString& name)
{
    setPanelOrientation(
        name.compare(QStringLiteral("vertical"),Qt::CaseInsensitive)==0 ? Qt::Vertical : Qt::Horizontal
    );
}

QString FileDropOverlay::panelOrientationName() const
{
    return pimpl->panelOrientation==Qt::Vertical ? QStringLiteral("vertical") : QStringLiteral("horizontal");
}

//--------------------------------------------------------------------------

bool FileDropOverlay::isActive() const noexcept
{
    return pimpl->active;
}

//--------------------------------------------------------------------------

bool FileDropOverlay::hasImages() const noexcept
{
    return pimpl->hasImages;
}

//--------------------------------------------------------------------------

FileDropOverlay::Panel FileDropOverlay::hoveredPanel() const noexcept
{
    return pimpl->hoveredPanel;
}

//--------------------------------------------------------------------------

QFrame* FileDropOverlay::panelFrame(Panel panel) const
{
    switch (panel)
    {
        case (Panel::Documents): return pimpl->documentsPanel;
        case (Panel::Images): return pimpl->imagesPanel;
        case (Panel::Photos): return pimpl->photosPanel;

        // The frames that updateFolderPanels() fills for a folder payload: "files" is the first
        // frame of the pair, "archive" is the second one, or the only one in ArchiveOnly mode.
        case (Panel::FolderFiles):
            return pimpl->imagesMode==ImagesMode::FullAndNormal ? pimpl->imagesPanel : pimpl->documentsPanel;
        case (Panel::FolderArchive):
            return pimpl->folderMode==FolderMode::ArchiveOnly ? pimpl->documentsPanel : pimpl->photosPanel;

        case (Panel::None): break;
    }
    return nullptr;
}

//--------------------------------------------------------------------------

// Every setter below just stores the text and, while active, calls updatePanels() to refresh
// whatever is currently visible -- simpler and just as cheap as gating each one on the specific
// hasImages/imagesMode combination its own panel is shown under.

void FileDropOverlay::setSingleCaption(const QString& text)
{
    pimpl->singleCaption=text;
    if (pimpl->active)
    {
        updatePanels();
    }
}

QString FileDropOverlay::singleCaption() const
{
    return pimpl->singleCaption;
}

void FileDropOverlay::setSingleSubtitle(const QString& text)
{
    pimpl->singleSubtitle=text;
    if (pimpl->active)
    {
        updatePanels();
    }
}

QString FileDropOverlay::singleSubtitle() const
{
    return pimpl->singleSubtitle;
}

//--------------------------------------------------------------------------

void FileDropOverlay::setDocumentsCaption(const QString& text)
{
    pimpl->documentsCaption=text;
    if (pimpl->active)
    {
        updatePanels();
    }
}

QString FileDropOverlay::documentsCaption() const
{
    return pimpl->documentsCaption;
}

void FileDropOverlay::setDocumentsSubtitle(const QString& text)
{
    pimpl->documentsSubtitle=text;
    if (pimpl->active)
    {
        updatePanels();
    }
}

QString FileDropOverlay::documentsSubtitle() const
{
    return pimpl->documentsSubtitle;
}

//--------------------------------------------------------------------------

void FileDropOverlay::setImagesCaption(const QString& text)
{
    pimpl->imagesCaption=text;
    if (pimpl->active)
    {
        updatePanels();
    }
}

QString FileDropOverlay::imagesCaption() const
{
    return pimpl->imagesCaption;
}

void FileDropOverlay::setImagesSubtitle(const QString& text)
{
    pimpl->imagesSubtitle=text;
    if (pimpl->active)
    {
        updatePanels();
    }
}

QString FileDropOverlay::imagesSubtitle() const
{
    return pimpl->imagesSubtitle;
}

//--------------------------------------------------------------------------

void FileDropOverlay::setNormalImagesCaption(const QString& text)
{
    pimpl->normalImagesCaption=text;
    if (pimpl->active)
    {
        updatePanels();
    }
}

QString FileDropOverlay::normalImagesCaption() const
{
    return pimpl->normalImagesCaption;
}

void FileDropOverlay::setNormalImagesSubtitle(const QString& text)
{
    pimpl->normalImagesSubtitle=text;
    if (pimpl->active)
    {
        updatePanels();
    }
}

QString FileDropOverlay::normalImagesSubtitle() const
{
    return pimpl->normalImagesSubtitle;
}

//--------------------------------------------------------------------------

void FileDropOverlay::setPhotosCaption(const QString& text)
{
    pimpl->photosCaption=text;
    if (pimpl->active)
    {
        updatePanels();
    }
}

QString FileDropOverlay::photosCaption() const
{
    return pimpl->photosCaption;
}

void FileDropOverlay::setPhotosSubtitle(const QString& text)
{
    pimpl->photosSubtitle=text;
    if (pimpl->active)
    {
        updatePanels();
    }
}

QString FileDropOverlay::photosSubtitle() const
{
    return pimpl->photosSubtitle;
}

//--------------------------------------------------------------------------

void FileDropOverlay::setFolderFilesCaption(const QString& text)
{
    pimpl->folderFilesCaption=text;
    if (pimpl->active)
    {
        updatePanels();
    }
}

QString FileDropOverlay::folderFilesCaption() const
{
    return pimpl->folderFilesCaption;
}

void FileDropOverlay::setFolderFilesSubtitle(const QString& text)
{
    pimpl->folderFilesSubtitle=text;
    if (pimpl->active)
    {
        updatePanels();
    }
}

QString FileDropOverlay::folderFilesSubtitle() const
{
    return pimpl->folderFilesSubtitle;
}

void FileDropOverlay::setFolderArchiveCaption(const QString& text)
{
    pimpl->folderArchiveCaption=text;
    if (pimpl->active)
    {
        updatePanels();
    }
}

QString FileDropOverlay::folderArchiveCaption() const
{
    return pimpl->folderArchiveCaption;
}

void FileDropOverlay::setFolderArchiveSubtitle(const QString& text)
{
    pimpl->folderArchiveSubtitle=text;
    if (pimpl->active)
    {
        updatePanels();
    }
}

QString FileDropOverlay::folderArchiveSubtitle() const
{
    return pimpl->folderArchiveSubtitle;
}

//--------------------------------------------------------------------------

void FileDropOverlay::setLeaveWatchdogIntervalMs(int ms)
{
    pimpl->leaveWatchdogIntervalMs=ms;
    if (pimpl->active)
    {
        restartLeaveWatchdog();
    }
}

int FileDropOverlay::leaveWatchdogIntervalMs() const noexcept
{
    return pimpl->leaveWatchdogIntervalMs;
}

//--------------------------------------------------------------------------

bool FileDropOverlay::acceptsMimeData(const QMimeData* mimeData)
{
    if (mimeData==nullptr)
    {
        return false;
    }
    if (mimeData->hasUrls())
    {
        return true;
    }
    if (mimeData->hasImage())
    {
        return true;
    }
    for (const auto& fmt : acceptedImageMimeFormats())
    {
        if (mimeData->hasFormat(fmt))
        {
            return true;
        }
    }
    return false;
}

//--------------------------------------------------------------------------

void FileDropOverlay::showForMimeData(const QMimeData* mimeData)
{
    if (isBlockedSource(mimeData))
    {
        // Belt-and-braces: the two normal gates (eventFilter's DragEnter case and this widget's
        // own dragEnterEvent()) already refuse before this is ever reached in the autoShow path,
        // but a consumer driving the overlay manually (setAutoShow(false)) calls this directly,
        // so the block must hold here too.
        return;
    }

    // A single folder is its own case and wins over the image panels. The scan is bounded (it
    // stops at the first subfolder or the first file past the limit) so it is fine to run here,
    // on drag-enter.
    pimpl->folderMode=FolderMode::None;
    if (pimpl->folderPanelsAllowed)
    {
        auto folder=mimeDataSingleLocalFolder(mimeData);
        if (!folder.isEmpty())
        {
            pimpl->folderMode=scanFolderForUpload(folder,pimpl->folderFilesMaxCount).filesEligible()
                ? FolderMode::FilesAndArchive
                : FolderMode::ArchiveOnly;
        }
    }

    pimpl->hasImages=pimpl->folderMode==FolderMode::None
        && pimpl->imagesPanelAllowed
        && mimeDataHasImages(mimeData);
    setHoveredPanel(Panel::None);
    updatePanels();

    auto wasActive=pimpl->active;
    pimpl->active=true;

    updateGeometryFromHost();
    show();
    raise();

    pimpl->escShortcut->setEnabled(true);
    restartLeaveWatchdog();

    if (!wasActive)
    {
        emit activeChanged(true);
    }
}

//--------------------------------------------------------------------------

void FileDropOverlay::dismiss()
{
    if (!pimpl->active)
    {
        return;
    }

    pimpl->active=false;
    setHoveredPanel(Panel::None);
    stopLeaveWatchdog();
    pimpl->escShortcut->setEnabled(false);
    hide();

    emit activeChanged(false);
}

//--------------------------------------------------------------------------

void FileDropOverlay::updateGeometryFromHost()
{
    if (pimpl->host!=nullptr)
    {
        setGeometry(pimpl->host->rect());
    }
}

//--------------------------------------------------------------------------

void FileDropOverlay::rebuildPanelsLayout()
{
    // Layout::box() deletes this widget's current layout (if any) before creating the new one --
    // that only detaches the panels from it, it does not destroy them (a QLayout does not own
    // the widgets placed into it), so all three survive to be re-added below. See the
    // constructor's own comment on why panel construction and layout assembly are kept separate.
    // Only two of the three are ever visible at once (updatePanels()), but all three stay in the
    // layout permanently -- a hidden widget is skipped by the layout, so there is no need to
    // add/remove on every hasImages/imagesMode change.
    //
    // The first panel of the pair depends on imagesMode(): documentsPanel in DocumentsAndNormal,
    // imagesPanel in FullAndNormal -- photosPanel (the `normal` rung) is always second. When
    // !hasImages documentsPanel is the only visible panel regardless of its layout position, so
    // its place in the FullAndNormal ordering below is immaterial.
    auto* layout=Layout::box(this,pimpl->panelOrientation);
    if (pimpl->imagesMode==ImagesMode::FullAndNormal)
    {
        layout->addWidget(pimpl->imagesPanel,1);
        layout->addWidget(pimpl->photosPanel,1);
        layout->addWidget(pimpl->documentsPanel,1);
    }
    else
    {
        layout->addWidget(pimpl->documentsPanel,1);
        layout->addWidget(pimpl->photosPanel,1);
        layout->addWidget(pimpl->imagesPanel,1);
    }
}

//--------------------------------------------------------------------------

void FileDropOverlay::updatePanels()
{
    if (pimpl->folderMode!=FolderMode::None)
    {
        updateFolderPanels();
        return;
    }

    auto fullAndNormal=pimpl->imagesMode==ImagesMode::FullAndNormal;

    pimpl->imagesPanel->setVisible(pimpl->hasImages && fullAndNormal);
    pimpl->photosPanel->setVisible(pimpl->hasImages);
    pimpl->documentsPanel->setVisible(!pimpl->hasImages || !fullAndNormal);

    if (pimpl->hasImages)
    {
        if (fullAndNormal)
        {
            pimpl->imagesIcon->setSvgIcon(pimpl->svgImagesIcon);
            pimpl->imagesCaptionLabel->setText(pimpl->imagesCaption);
            pimpl->imagesSubtitleLabel->setText(pimpl->imagesSubtitle);
            pimpl->imagesSubtitleLabel->setVisible(!pimpl->imagesSubtitle.isEmpty());

            pimpl->photosIcon->setSvgIcon(pimpl->svgPhotosIcon);
            pimpl->photosCaptionLabel->setText(pimpl->photosCaption);
            pimpl->photosSubtitleLabel->setText(pimpl->photosSubtitle);
            pimpl->photosSubtitleLabel->setVisible(!pimpl->photosSubtitle.isEmpty());
        }
        else
        {
            pimpl->documentsIcon->setSvgIcon(pimpl->svgDocumentsIcon);
            pimpl->documentsCaptionLabel->setText(pimpl->documentsCaption);
            pimpl->documentsSubtitleLabel->setText(pimpl->documentsSubtitle);
            pimpl->documentsSubtitleLabel->setVisible(!pimpl->documentsSubtitle.isEmpty());

            pimpl->photosIcon->setSvgIcon(pimpl->svgPhotosIcon);
            pimpl->photosCaptionLabel->setText(pimpl->normalImagesCaption);
            pimpl->photosSubtitleLabel->setText(pimpl->normalImagesSubtitle);
            pimpl->photosSubtitleLabel->setVisible(!pimpl->normalImagesSubtitle.isEmpty());
        }
    }
    else
    {
        pimpl->documentsIcon->setSvgIcon(pimpl->svgUploadIcon);
        pimpl->documentsCaptionLabel->setText(pimpl->singleCaption);
        pimpl->documentsSubtitleLabel->setText(pimpl->singleSubtitle);
        pimpl->documentsSubtitleLabel->setVisible(!pimpl->singleSubtitle.isEmpty());
    }
}

//--------------------------------------------------------------------------

// A folder payload reuses the three existing panel frames, as ImagesMode already does for the
// image pair -- so the layout, QSS and hover handling need nothing of their own. The pair's
// first frame (imagesPanel in FullAndNormal, documentsPanel otherwise, the same choice
// rebuildPanelsLayout() makes) shows "files" and photosPanel, always second, shows "archive".
// "Archive only" is the single full-area panel, documentsPanel, exactly like the single panel
// of a payload without images.
void FileDropOverlay::updateFolderPanels()
{
    auto fill=[](
            RoundedImage* icon,
            Label* captionLabel,
            Label* subtitleLabel,
            const std::shared_ptr<SvgIcon>& svgIcon,
            const QString& caption,
            const QString& subtitle
        )
    {
        icon->setSvgIcon(svgIcon);
        captionLabel->setText(caption);
        subtitleLabel->setText(subtitle);
        subtitleLabel->setVisible(!subtitle.isEmpty());
    };

    if (pimpl->folderMode==FolderMode::FilesAndArchive)
    {
        auto fullAndNormal=pimpl->imagesMode==ImagesMode::FullAndNormal;

        pimpl->imagesPanel->setVisible(fullAndNormal);
        pimpl->documentsPanel->setVisible(!fullAndNormal);
        pimpl->photosPanel->setVisible(true);

        if (fullAndNormal)
        {
            fill(pimpl->imagesIcon,pimpl->imagesCaptionLabel,pimpl->imagesSubtitleLabel,
                 pimpl->svgFolderFilesIcon,pimpl->folderFilesCaption,pimpl->folderFilesSubtitle);
        }
        else
        {
            fill(pimpl->documentsIcon,pimpl->documentsCaptionLabel,pimpl->documentsSubtitleLabel,
                 pimpl->svgFolderFilesIcon,pimpl->folderFilesCaption,pimpl->folderFilesSubtitle);
        }
        fill(pimpl->photosIcon,pimpl->photosCaptionLabel,pimpl->photosSubtitleLabel,
             pimpl->svgArchiveIcon,pimpl->folderArchiveCaption,pimpl->folderArchiveSubtitle);
        return;
    }

    pimpl->imagesPanel->setVisible(false);
    pimpl->photosPanel->setVisible(false);
    pimpl->documentsPanel->setVisible(true);
    fill(pimpl->documentsIcon,pimpl->documentsCaptionLabel,pimpl->documentsSubtitleLabel,
         pimpl->svgArchiveIcon,pimpl->folderArchiveCaption,pimpl->folderArchiveSubtitle);
}

//--------------------------------------------------------------------------

// `slot` is the frame's fixed identity (documentsPanel=Documents, imagesPanel=Images,
// photosPanel=Photos); what that frame means to the consumer depends on the payload.
FileDropOverlay::Panel FileDropOverlay::reportedPanel(Panel slot) const noexcept
{
    switch (pimpl->folderMode)
    {
        case (FolderMode::FilesAndArchive):
            // The pair's first frame (documents or images, whichever is visible) is "files".
            return slot==Panel::Photos ? Panel::FolderArchive : Panel::FolderFiles;

        case (FolderMode::ArchiveOnly):
            return Panel::FolderArchive;

        case (FolderMode::None):
            break;
    }
    return slot;
}

//--------------------------------------------------------------------------

void FileDropOverlay::updateIcons()
{
    pimpl->svgUploadIcon=fileDropOverlayIcon(QStringLiteral("upload"),this);
    pimpl->svgDocumentsIcon=fileDropOverlayIcon(QStringLiteral("documents"),this);
    pimpl->svgImagesIcon=fileDropOverlayIcon(QStringLiteral("images"),this);
    pimpl->svgPhotosIcon=fileDropOverlayIcon(QStringLiteral("photos"),this);
    pimpl->svgFolderFilesIcon=fileDropOverlayIcon(QStringLiteral("folderFiles"),this);
    pimpl->svgArchiveIcon=fileDropOverlayIcon(QStringLiteral("archive"),this);
}

//--------------------------------------------------------------------------

void FileDropOverlay::setHoveredPanel(Panel panel)
{
    if (pimpl->hoveredPanel==panel)
    {
        return;
    }

    // Compared against what each frame is reported as for the current payload, not against its
    // fixed identity -- in folder mode the same three frames carry FolderFiles/FolderArchive.
    // A frame that is hidden in the current layout can be flagged too; that is harmless, and
    // dismiss() clears every frame again.
    applyPanelHovered(pimpl->documentsPanel,pimpl->documentsIcon,pimpl->documentsCaptionLabel,pimpl->documentsSubtitleLabel,panel==reportedPanel(Panel::Documents));
    applyPanelHovered(pimpl->imagesPanel,pimpl->imagesIcon,pimpl->imagesCaptionLabel,pimpl->imagesSubtitleLabel,panel==reportedPanel(Panel::Images));
    applyPanelHovered(pimpl->photosPanel,pimpl->photosIcon,pimpl->photosCaptionLabel,pimpl->photosSubtitleLabel,panel==reportedPanel(Panel::Photos));

    pimpl->hoveredPanel=panel;

    if (pimpl->active)
    {
        emit panelHovered(panel);
    }
}

//--------------------------------------------------------------------------

FileDropOverlay::Panel FileDropOverlay::panelAt(const QPoint& pos) const
{
    if (pimpl->folderMode==FolderMode::ArchiveOnly)
    {
        return Panel::FolderArchive;
    }

    if (!pimpl->hasImages && pimpl->folderMode==FolderMode::None)
    {
        return Panel::Documents;
    }

    // First panel of the pair depends on imagesMode() -- see rebuildPanelsLayout(); photosPanel
    // is always second and always added right after it. For a folder payload the pair is the
    // same two frames, reported as FolderFiles and FolderArchive (updateFolderPanels()).
    auto fullAndNormal=pimpl->imagesMode==ImagesMode::FullAndNormal;
    auto* firstPanel=fullAndNormal ? pimpl->imagesPanel : pimpl->documentsPanel;
    const auto folderPair=pimpl->folderMode==FolderMode::FilesAndArchive;
    auto firstPanelResult=folderPair ? Panel::FolderFiles : (fullAndNormal ? Panel::Images : Panel::Documents);
    const auto secondPanelResult=folderPair ? Panel::FolderArchive : Panel::Photos;

    // Midpoint split, not strict rect containment, so the padding band and inter-panel gap have
    // no dead zone -- panelAt() always resolves to one panel or the other. Split on the axis the
    // layout actually arranges the panels along.
    if (pimpl->panelOrientation==Qt::Vertical)
    {
        auto split=(firstPanel->geometry().bottom()+pimpl->photosPanel->geometry().top())/2;
        return pos.y()<split ? firstPanelResult : secondPanelResult;
    }

    auto split=(firstPanel->geometry().right()+pimpl->photosPanel->geometry().left())/2;
    return pos.x()<split ? firstPanelResult : secondPanelResult;
}

//--------------------------------------------------------------------------

void FileDropOverlay::handleDrop(const QMimeData* mimeData, const QPoint& pos)
{
    auto panel=panelAt(pos);
    dismiss();
    emit dropped(panel,mimeData);
}

//--------------------------------------------------------------------------

void FileDropOverlay::restartLeaveWatchdog()
{
    if (pimpl->leaveWatchdogIntervalMs<=0)
    {
        stopLeaveWatchdog();
        return;
    }
    pimpl->leaveWatchdog->start(pimpl->leaveWatchdogIntervalMs);
}

//--------------------------------------------------------------------------

void FileDropOverlay::stopLeaveWatchdog()
{
    pimpl->leaveWatchdog->stop();
}

//--------------------------------------------------------------------------

void FileDropOverlay::checkPointerLeft()
{
    if (!pimpl->active)
    {
        stopLeaveWatchdog();
        return;
    }

    QRect globalRect(mapToGlobal(QPoint(0,0)),size());
    if (!globalRect.contains(QCursor::pos()))
    {
        dismiss();
    }
}

//--------------------------------------------------------------------------

bool FileDropOverlay::eventFilter(QObject* watched, QEvent* event)
{
    if (watched!=pimpl->host)
    {
        return QFrame::eventFilter(watched,event);
    }

    switch (event->type())
    {
        case (QEvent::Resize):
        {
            updateGeometryFromHost();
        }
        break;

        case (QEvent::ChildAdded):
        case (QEvent::Show):
        {
            // Keep the overlay last in the host's child list -- and therefore on top -- even if
            // the host adds children (or is re-shown) after install() was called.
            raise();
        }
        break;

        case (QEvent::Hide):
        case (QEvent::WindowDeactivate):
        {
            // Cheap insurance: while visible the overlay blocks all mouse input to the host, so
            // a host that stops being usable (hidden, or the window loses activation mid-drag)
            // must never leave the overlay stuck up.
            dismiss();
        }
        break;

        case (QEvent::DragEnter):
        {
            if (pimpl->autoShow)
            {
                auto* dragEvent=static_cast<QDragEnterEvent*>(event);
                if (acceptsMimeData(dragEvent->mimeData()) && !isBlockedSource(dragEvent->mimeData()))
                {
                    dragEvent->acceptProposedAction();
                    showForMimeData(dragEvent->mimeData());
                    return true;
                }
            }
        }
        break;

        case (QEvent::DragMove):
        {
            if (pimpl->autoShow && pimpl->active)
            {
                auto* dragEvent=static_cast<QDragMoveEvent*>(event);
                dragEvent->acceptProposedAction();
                return true;
            }
        }
        break;

        case (QEvent::DragLeave):
        {
            if (pimpl->active)
            {
                // Swallowed on purpose -- see the class docs: this fires the instant Qt hands
                // the drag target from the host over to this overlay, and does not mean the
                // pointer actually left. Acting on it here would immediately hide the overlay,
                // handing the target straight back to the host, which would show it again on
                // the very next drag-move -- an infinite show/hide loop.
                return true;
            }
        }
        break;

        case (QEvent::Drop):
        {
            if (pimpl->autoShow && pimpl->active)
            {
                // A real, reachable path: on macOS a drag held still after entering (no further
                // pointer movement) never hands the target off from the host to this overlay --
                // see handleDrop()'s caller here vs. dropEvent() below -- so the drop still
                // lands on the host and must be handled from here or it would be lost.
                auto* dropEv=static_cast<QDropEvent*>(event);
                handleDrop(dropEv->mimeData(),dropEv->position().toPoint());
                dropEv->acceptProposedAction();
                return true;
            }
        }
        break;

        default:
            break;
    }

    return false;
}

//--------------------------------------------------------------------------

void FileDropOverlay::dragEnterEvent(QDragEnterEvent* event)
{
    if (acceptsMimeData(event->mimeData()) && !isBlockedSource(event->mimeData()))
    {
        event->acceptProposedAction();
        if (!pimpl->active)
        {
            showForMimeData(event->mimeData());
        }
    }
}

//--------------------------------------------------------------------------

void FileDropOverlay::dragMoveEvent(QDragMoveEvent* event)
{
    event->acceptProposedAction();
    setHoveredPanel(panelAt(event->position().toPoint()));
    restartLeaveWatchdog();
}

//--------------------------------------------------------------------------

void FileDropOverlay::dragLeaveEvent(QDragLeaveEvent* /* event */)
{
    // Trustworthy here specifically because nothing inside this overlay accepts drops (the
    // panels don't -- see the class docs), so a leave delivered directly to the overlay itself
    // can only mean the pointer really left it.
    dismiss();
}

//--------------------------------------------------------------------------

void FileDropOverlay::dropEvent(QDropEvent* event)
{
    handleDrop(event->mimeData(),event->position().toPoint());
    event->acceptProposedAction();
}

//--------------------------------------------------------------------------

}
