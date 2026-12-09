/**
@copyright Evgeny Sidorov 2022

This software is dual-licensed. Choose the appropriate license for your project.

1. The GNU GENERAL PUBLIC LICENSE, Version 3.0
     (see accompanying file [LICENSE-GPLv3.md](LICENSE-GPLv3.md) or copy at https://www.gnu.org/licenses/gpl-3.0.txt)
    
2. The GNU LESSER GENERAL PUBLIC LICENSE, Version 3.0
     (see accompanying file [LICENSE-LGPLv3.md](LICENSE-LGPLv3.md) or copy at https://www.gnu.org/licenses/lgpl-3.0.txt).

You may select, at your option, one of the above-listed licenses.

*/

/****************************************************************************/

/** @file uise/desktop/simpleimageeditor.cpp
*
*  Defines SimpleImageEditor.
*
*/

/****************************************************************************/

#include <QPointer>
#include <QFileDialog>
#include <QTimer>
#include <QScrollBar>

#include <QGraphicsView>
#include <QGraphicsScene>
#include <QGraphicsRectItem>
#include <QGraphicsPixmapItem>
#include <QGraphicsItemGroup>
#include <QStyleOptionGraphicsItem>

#include <QLineEdit>
#include <QSpinBox>
#include <QLabel>

#include <QtColorWidgets/HueSlider>

#include <uise/desktop/utils/layout.hpp>
#include <uise/desktop/utils/graphicsviewzoom.hpp>
#include <uise/desktop/style.hpp>
#include <uise/desktop/imagecropper.hpp>
#include <uise/desktop/pushbutton.hpp>
#include <uise/desktop/dropdownmenu.hpp>
#include <uise/desktop/freehanddrawview.hpp>
#include <uise/desktop/simpleimageeditor.hpp>

// Written as the literal namespace, not the UISE_DESKTOP_NAMESPACE_BEGIN macro: lupdate cannot expand a macro-opened
// namespace, so it records tr() calls in this file under an unqualified context that does not
// match what moc (a real preprocessor) resolves at runtime -- translations for every string here
// would silently stay in English. Do not revert to the macro form. See task-localization-framework.md.
namespace uise {

namespace {

enum CropMenuId
{
    CropMenuOff=0,
    CropMenuSquare=1,
    CropMenuRectangular=2
};

}

/********************* SimpleImageEditorWidget *****************************/

class SimpleImageEditorWidget_p
{
    public:

        SimpleImageEditor* ctrl;

        QBoxLayout* layout;

        FreeHandDrawView *view;
        QGraphicsScene *scene;
        QGraphicsPixmapItem *imageItem = nullptr;
        CropRectItem *cropperItem = nullptr;
        GraphicsViewZoom *zoom = nullptr;

        QFrame* controlsFrame;
        QFrame* mainButtonsFrame;
        PushButton* rotate;
        PushButton* rotateClockwise;
        PushButton* flipHorizontal;
        PushButton* flipVertical;
        PushButton* zoomIn;
        PushButton* zoomOut;
        PushButton* crop;
        DropdownMenu* cropMenu;
        std::shared_ptr<SvgIcon> cropOffIcon;
        std::shared_ptr<SvgIcon> cropSquareIcon;
        std::shared_ptr<SvgIcon> cropRectangularIcon;
        bool updatingCropMenu=false;
        PushButton* freeHandDraw;

        QFrame* freeHandDrawFrame;
        PushButton* freeHandDrawUndo;
        PushButton* freeHandDrawRedo;
        PushButton* freeHandDrawAccept;
        QSpinBox* freeHandDrawPenWidth;
        PushButton* freeHandDrawCancel;
        color_widgets::HueSlider* freeHandColor;

        QFrame* fileBrowserFrame;
        QLineEdit* filenameEdit;
        PushButton* browseFile;

        QGraphicsItemGroup* itemGroup=nullptr;

        int angle=0;
};

//--------------------------------------------------------------------------

SimpleImageEditorWidget::SimpleImageEditorWidget(SimpleImageEditor* ctrl, QWidget* parent)
    : WidgetQFrame(parent),
      pimpl(std::make_unique<SimpleImageEditorWidget_p>())
{
    pimpl->ctrl=ctrl;

    pimpl->layout=Layout::vertical(this);

    pimpl->view = new FreeHandDrawView(this);
    // Distinct object name so imageeditor.qss can override just this view's background
    // (reset.qss's generic QGraphicsView rule would otherwise apply here too, same as to
    // ImageViewer/DirectoryImagesViewer's own views).
    pimpl->view->setObjectName("imageEditorView");
    pimpl->scene = new QGraphicsScene(this);
    pimpl->view->setScene(pimpl->scene);
    pimpl->layout->addWidget(pimpl->view,1);

    // Panning is already handled entirely by GraphicsViewZoom's own drag/scrollbar-value logic, not
    // by the user interacting with a visible scrollbar -- see imageviewer.cpp's identical setting
    // for the reasoning this mirrors: with ScrollBarAsNeeded, a scale change can toggle a scrollbar's
    // visibility, which resizes the viewport, which (in fixed-on-screen crop mode) re-enters
    // FreeHandDrawView::resizeEvent() -> CropRectItem::adjustCropRect() -> frameChanged() ->
    // GraphicsViewZoom::reapplyLimits() -> another scale change -- an infinite scale/resize
    // feedback loop right at the cover-scale floor (the "hangs zooming out" bug this fixes).
    pimpl->view->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    pimpl->view->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);

    pimpl->zoom=new GraphicsViewZoom(pimpl->view,this);
    pimpl->zoom->setPanButtons(Qt::LeftButton|Qt::MiddleButton);
    pimpl->zoom->setPanFilter(
        [this](const QPoint& viewportPos)
        {
            // Freehand draw owns left-drag while enabled; a cropper (when present) owns drags
            // that land on its rect/handles (see CropRectItem::handleAt()) -- only the dimmed
            // margin outside it, or the whole image when there is no cropper, is a pan surface.
            if (pimpl->view->isFreeHandDrawEnabled())
            {
                return false;
            }
            if (pimpl->cropperItem==nullptr)
            {
                return true;
            }
            auto scenePos=pimpl->view->mapToScene(viewportPos);
            return pimpl->cropperItem->handleAt(scenePos)==CropRectItem::NoHandle;
        }
    );

    pimpl->controlsFrame=new QFrame(this);
    pimpl->controlsFrame->setObjectName("controlsFrame");
    pimpl->layout->addWidget(pimpl->controlsFrame);
    auto cl=Layout::horizontal(pimpl->controlsFrame);
    cl->addStretch(1);

    pimpl->mainButtonsFrame=new QFrame(pimpl->controlsFrame);
    pimpl->mainButtonsFrame->setObjectName("mainButtonsFrame");
    auto ml=Layout::horizontal(pimpl->mainButtonsFrame);
    cl->addWidget(pimpl->mainButtonsFrame);

    pimpl->rotate=new PushButton(pimpl->mainButtonsFrame);
    pimpl->rotate->setToolTip(tr("Rotate"));
    pimpl->rotate->setSvgIcon(Style::instance().svgIconLocator().icon("ImageEditor::rotate",this));
    ml->addWidget(pimpl->rotate);
    connect(
        pimpl->rotate,
        &PushButton::clicked,
        pimpl->ctrl,
        &AbstractImageEditor::rotate
    );
    pimpl->rotateClockwise=new PushButton(pimpl->mainButtonsFrame);
    pimpl->rotateClockwise->setToolTip(tr("Rotate clockwise"));
    pimpl->rotateClockwise->setSvgIcon(Style::instance().svgIconLocator().icon("ImageEditor::rotate-clockwise",this));
    ml->addWidget(pimpl->rotateClockwise);
    connect(
        pimpl->rotateClockwise,
        &PushButton::clicked,
        pimpl->ctrl,
        &AbstractImageEditor::rotateClockwise
    );
    pimpl->flipHorizontal=new PushButton(pimpl->mainButtonsFrame);
    pimpl->flipHorizontal->setToolTip(tr("Flip horizontally"));
    pimpl->flipHorizontal->setSvgIcon(Style::instance().svgIconLocator().icon("ImageEditor::flip-horizontal",this));
    ml->addWidget(pimpl->flipHorizontal);
    connect(
        pimpl->flipHorizontal,
        &PushButton::clicked,
        pimpl->ctrl,
        &AbstractImageEditor::flipHorizontal
    );
    pimpl->flipVertical=new PushButton(pimpl->mainButtonsFrame);
    pimpl->flipVertical->setToolTip(tr("Flip vertically"));
    pimpl->flipVertical->setSvgIcon(Style::instance().svgIconLocator().icon("ImageEditor::flip-vertical",this));
    ml->addWidget(pimpl->flipVertical);
    connect(
        pimpl->flipVertical,
        &PushButton::clicked,
        pimpl->ctrl,
        &AbstractImageEditor::flipVertical
    );
    pimpl->zoomIn=new PushButton(pimpl->mainButtonsFrame);
    pimpl->zoomIn->setToolTip(tr("Zoom in"));
    pimpl->zoomIn->setSvgIcon(Style::instance().svgIconLocator().icon("ImageEditor::zoom-in",this));
    ml->addWidget(pimpl->zoomIn);
    connect(
        pimpl->zoomIn,
        &PushButton::clicked,
        pimpl->ctrl,
        &AbstractImageEditor::zoomIn
        );
    pimpl->zoomOut=new PushButton(pimpl->mainButtonsFrame);
    pimpl->zoomOut->setToolTip(tr("Zoom out"));
    pimpl->zoomOut->setSvgIcon(Style::instance().svgIconLocator().icon("ImageEditor::zoom-out",this));
    ml->addWidget(pimpl->zoomOut);
    connect(
        pimpl->zoomOut,
        &PushButton::clicked,
        pimpl->ctrl,
        &AbstractImageEditor::zoomOut
    );
    pimpl->cropOffIcon=Style::instance().svgIconLocator().icon("ImageEditor::crop",this);
    pimpl->cropSquareIcon=Style::instance().svgIconLocator().icon("ImageEditor::crop-square",this);
    pimpl->cropRectangularIcon=Style::instance().svgIconLocator().icon("ImageEditor::crop-rectangular",this);

    pimpl->crop=new PushButton(pimpl->mainButtonsFrame);
    pimpl->crop->setToolTip(tr("Cropping"));
    pimpl->crop->setSvgIcon(pimpl->cropSquareIcon);
    pimpl->crop->setVisible(false);
    ml->addWidget(pimpl->crop);

    pimpl->cropMenu=new DropdownMenu(this);
    auto cropMenuItemOff=MenuItem::checkable(CropMenuOff,tr("Cropping off"),false,pimpl->cropOffIcon);
    cropMenuItemOff.group=0;
    auto cropMenuItemSquare=MenuItem::checkable(CropMenuSquare,tr("Square cropping"),true,pimpl->cropSquareIcon);
    cropMenuItemSquare.group=0;
    auto cropMenuItemRectangular=MenuItem::checkable(CropMenuRectangular,tr("Rectangular cropping"),false,pimpl->cropRectangularIcon);
    cropMenuItemRectangular.group=0;
    pimpl->cropMenu->setItems({cropMenuItemOff,cropMenuItemSquare,cropMenuItemRectangular});
    pimpl->cropMenu->setCloseOnCheckableActivation(true);
    pimpl->cropMenu->attachTo(pimpl->crop);
    connect(
        pimpl->cropMenu,
        &DropdownMenu::itemToggled,
        this,
        [this](int id, bool checked)
        {
            if (!checked || pimpl->updatingCropMenu)
            {
                return;
            }
            switch (id)
            {
                case CropMenuOff:
                    pimpl->ctrl->setCropMode(AbstractImageEditor::CropMode::Off);
                    break;
                case CropMenuSquare:
                    pimpl->ctrl->setCropMode(AbstractImageEditor::CropMode::Square);
                    break;
                case CropMenuRectangular:
                    pimpl->ctrl->setCropMode(AbstractImageEditor::CropMode::Rectangular);
                    break;
            }
        }
    );

    pimpl->freeHandDraw=new PushButton(pimpl->mainButtonsFrame);
    pimpl->freeHandDraw->setToolTip(tr("Freehand draw"));
    pimpl->freeHandDraw->setSvgIcon(Style::instance().svgIconLocator().icon("ImageEditor::brush",this));
    ml->addWidget(pimpl->freeHandDraw);
    connect(
        pimpl->freeHandDraw,
        &PushButton::toggled,
        pimpl->ctrl,
        &AbstractImageEditor::setFreeHandDrawMode
    );
    pimpl->freeHandDraw->setCheckable(true);

    pimpl->freeHandDrawFrame=new QFrame(pimpl->controlsFrame);
    pimpl->freeHandDrawFrame->setObjectName("freeHandDrawFrame");
    pimpl->freeHandDrawFrame->setSizePolicy(QSizePolicy::Fixed,QSizePolicy::Fixed);
    auto fhwl=Layout::horizontal(pimpl->freeHandDrawFrame);
    cl->addWidget(pimpl->freeHandDrawFrame);

    pimpl->freeHandDrawAccept=new PushButton(pimpl->controlsFrame);
    pimpl->freeHandDrawAccept->setToolTip(tr("Accept freehand drawing"));
    pimpl->freeHandDrawAccept->setSvgIcon(Style::instance().svgIconLocator().icon("ImageEditor::accept",this));
    fhwl->addWidget(pimpl->freeHandDrawAccept);
    connect(
        pimpl->freeHandDrawAccept,
        &PushButton::clicked,
        pimpl->ctrl,
        &SimpleImageEditor::acceptFreeHandDraw
    );
    pimpl->freeHandDrawCancel=new PushButton(pimpl->controlsFrame);
    pimpl->freeHandDrawCancel->setToolTip(tr("Cancel freehand drawing"));
    pimpl->freeHandDrawCancel->setSvgIcon(Style::instance().svgIconLocator().icon("ImageEditor::cancel",this));
    fhwl->addWidget(pimpl->freeHandDrawCancel);
    connect(
        pimpl->freeHandDrawCancel,
        &PushButton::clicked,
        pimpl->ctrl,
        &SimpleImageEditor::cancelFreeHandDraw
    );
    pimpl->freeHandDrawUndo=new PushButton(pimpl->controlsFrame);
    pimpl->freeHandDrawUndo->setToolTip(tr("Undo"));
    pimpl->freeHandDrawUndo->setSvgIcon(Style::instance().svgIconLocator().icon("ImageEditor::undo",this));
    fhwl->addWidget(pimpl->freeHandDrawUndo);
    connect(
        pimpl->freeHandDrawUndo,
        &PushButton::clicked,
        pimpl->view,
        &FreeHandDrawView::undoHandDraw
    );
    pimpl->freeHandDrawRedo=new PushButton(pimpl->controlsFrame);
    pimpl->freeHandDrawRedo->setToolTip(tr("Redo"));
    pimpl->freeHandDrawRedo->setSvgIcon(Style::instance().svgIconLocator().icon("ImageEditor::redo",this));
    fhwl->addWidget(pimpl->freeHandDrawRedo);
    connect(
        pimpl->freeHandDrawRedo,
        &PushButton::clicked,
        pimpl->view,
        &FreeHandDrawView::redoHandDraw
    );
    pimpl->freeHandColor=new color_widgets::HueSlider(pimpl->controlsFrame);
    pimpl->freeHandColor->setObjectName("freeHandColor");
    pimpl->freeHandColor->setToolTip(tr("Pen color"));
    fhwl->addWidget(pimpl->freeHandColor);
    connect(
        pimpl->freeHandColor,
        &color_widgets::HueSlider::colorChanged,
        pimpl->view,
        &FreeHandDrawView::setPenColor
    );
    pimpl->freeHandDrawPenWidth=new QSpinBox(pimpl->controlsFrame);
    pimpl->freeHandDrawPenWidth->setObjectName("freeHanPenWidth");
    pimpl->freeHandDrawPenWidth->setToolTip(tr("Pen width"));
    pimpl->freeHandDrawPenWidth->setMinimum(2);
    pimpl->freeHandDrawPenWidth->setMaximum(100);
    pimpl->freeHandDrawPenWidth->setValue(pimpl->view->penWidth());
    fhwl->addWidget(pimpl->freeHandDrawPenWidth);
    connect(
        pimpl->freeHandDrawPenWidth,
        &QSpinBox::valueChanged,
        pimpl->view,
        &FreeHandDrawView::setPenWidth
    );

    pimpl->freeHandDrawFrame->setVisible(false);

    cl->addStretch(1);
    pimpl->controlsFrame->setVisible(false);

    pimpl->fileBrowserFrame=new QFrame(this);
    pimpl->fileBrowserFrame->setObjectName("fileBrowserFrame");
    pimpl->layout->addWidget(pimpl->fileBrowserFrame);
    auto fl=Layout::horizontal(pimpl->fileBrowserFrame);
    pimpl->filenameEdit=new QLineEdit(pimpl->fileBrowserFrame);
    pimpl->filenameEdit->setObjectName("fileBrowserFrame");
    pimpl->filenameEdit->setPlaceholderText(tr("Select image file"));
    fl->addWidget(pimpl->filenameEdit,1);
    pimpl->browseFile=new PushButton(pimpl->fileBrowserFrame);
    pimpl->browseFile->setObjectName("fileBrowserFrame");
    pimpl->browseFile->setText(tr("Browse..."));
    fl->addWidget(pimpl->browseFile);

    connect(
        pimpl->browseFile,
        &PushButton::clicked,
        this,
        [this]()
        {
            QPointer<SimpleImageEditorWidget> guard{this};
            if (guard && guard->pimpl->ctrl!=nullptr)
            {
                QFileDialog::Options options;
                if (!pimpl->ctrl->isNativeFileDialog())
                {
                    options=QFileDialog::DontUseNativeDialog;
                }

                // *.tiff deliberately not offered -- see directoryimagesviewer.cpp's identical filter comment.
                auto filter=tr("Images (*.png *.jpg *.jpeg *.xpm *.bmp);;All files (*.*)");
                auto filename=QFileDialog::getOpenFileName(this,tr("Select image file"),pimpl->ctrl->folder(),filter,nullptr,options);
                if (guard)
                {
                    pimpl->filenameEdit->setText(filename);
                    pimpl->ctrl->loadImageFromFile(filename);
                    QFileInfo finf{filename};
                    if (finf.exists())
                    {
                        pimpl->ctrl->setFolder(finf.absolutePath());
                    }
                }
            }
        }
    );
}

//--------------------------------------------------------------------------

SimpleImageEditorWidget::~SimpleImageEditorWidget()
{}

/************************** SimpleImageEditor *****************************/

//--------------------------------------------------------------------------

Widget* SimpleImageEditor::doCreateActualWidget(QWidget* parent)
{
    m_widget=new SimpleImageEditorWidget(this,parent);
    doUpdateFilenameState();

    // Gesture/wheel zoom and drag-to-pan bypass zoomIn()/zoomOut() entirely (they act directly
    // on the view via GraphicsViewZoom's own event filter), so the crop rect needs the same
    // refresh those two get -- see refreshCropperForViewChange()'s own doc.
    connect(
        m_widget->pimpl->zoom,
        &GraphicsViewZoom::zoomChanged,
        this,
        &SimpleImageEditor::refreshCropperForViewChange
    );
    connect(
        m_widget->pimpl->zoom,
        &GraphicsViewZoom::panned,
        this,
        &SimpleImageEditor::refreshCropperForViewChange
    );

    return m_widget;
}

//--------------------------------------------------------------------------

void SimpleImageEditor::updateCropShape()
{
    if (m_widget->pimpl->cropperItem!=nullptr)
    {
        // Refreshed here too, not just in resetCropper() -- setSquare()/setEllipse() below
        // trigger adjustCropRect() on the EXISTING cropper item, which must know the CURRENT
        // zoom state rather than whatever was true when the item was last (re)constructed (the
        // zoom level can have changed since via zoomIn()/zoomOut(), which no longer rebuild the
        // cropper -- see refreshCropperForViewChange()).
        m_widget->pimpl->cropperItem->setLimitToVisibleArea(!m_widget->pimpl->zoom->isZoomed());
        m_widget->pimpl->cropperItem->setSquare(isSquareCrop());
        m_widget->pimpl->cropperItem->setEllipse(isEllipseCropPreview());
        m_widget->pimpl->cropperItem->update();
    }
}

//--------------------------------------------------------------------------

void SimpleImageEditor::updateCropEnabled()
{
    if (isCropEnabled())
    {
        resetCropper();
    }
    else
    {
        destroyCropper();
    }
}

//--------------------------------------------------------------------------

void SimpleImageEditor::updateCropButtonState()
{
    m_widget->pimpl->crop->setVisible(isCropButtonVisible());

    int checkedId=CropMenuSquare;
    std::shared_ptr<SvgIcon> icon=m_widget->pimpl->cropSquareIcon;
    switch (cropMode())
    {
        case CropMode::Off:
            icon=m_widget->pimpl->cropOffIcon;
            checkedId=CropMenuOff;
            break;
        case CropMode::Square:
            icon=m_widget->pimpl->cropSquareIcon;
            checkedId=CropMenuSquare;
            break;
        case CropMode::Rectangular:
            icon=m_widget->pimpl->cropRectangularIcon;
            checkedId=CropMenuRectangular;
            break;
    }
    m_widget->pimpl->crop->setSvgIcon(icon);

    m_widget->pimpl->updatingCropMenu=true;
    m_widget->pimpl->cropMenu->setItemChecked(CropMenuOff,checkedId==CropMenuOff);
    m_widget->pimpl->cropMenu->setItemChecked(CropMenuSquare,checkedId==CropMenuSquare);
    m_widget->pimpl->cropMenu->setItemChecked(CropMenuRectangular,checkedId==CropMenuRectangular);
    m_widget->pimpl->updatingCropMenu=false;
}

//--------------------------------------------------------------------------

void SimpleImageEditor::updateCropFrameMode()
{
    if (m_widget->pimpl->view!=nullptr)
    {
        // The scroll-blit optimisation behind Qt's default MinimalViewportUpdate would otherwise
        // smear a viewport-pinned overlay during a pan -- only the scrolled-in strip gets repainted,
        // and the crop frame is expected to stay static in exactly the region that strip excludes.
        m_widget->pimpl->view->setViewportUpdateMode(
            cropFrameMode()==CropFrameMode::FixedOnScreen
                ? QGraphicsView::FullViewportUpdate
                : QGraphicsView::MinimalViewportUpdate
        );
    }

    if (isCropEnabled())
    {
        resetCropper();
    }
    else
    {
        updateZoomLimitsForCropper();
    }
}

//--------------------------------------------------------------------------

void SimpleImageEditor::updateImageSizeLimits()
{
    if (m_widget->pimpl->cropperItem!=nullptr)
    {
        m_widget->pimpl->cropperItem->setMinimumImageSize(minimumImageSize());
        m_widget->pimpl->cropperItem->update();
    }
}

//--------------------------------------------------------------------------

void SimpleImageEditor::updateAspectRatio()
{
    if (m_widget->pimpl->cropperItem!=nullptr)
    {
        // See updateCropShape()'s own comment -- same reasoning applies here.
        m_widget->pimpl->cropperItem->setLimitToVisibleArea(!m_widget->pimpl->zoom->isZoomed());
        m_widget->pimpl->cropperItem->setKeepAspectRatio(keepAspectRatio());
        m_widget->pimpl->cropperItem->update();
    }
}

//--------------------------------------------------------------------------

void SimpleImageEditor::doLoadImage()
{
    destroyCropper();
    m_widget->pimpl->scene->clear();
    m_widget->pimpl->view->update();
    m_widget->pimpl->view->resetTransform();
    m_widget->pimpl->view->setSceneRect(QRectF{});
    m_widget->pimpl->cropperItem=nullptr;
    m_widget->pimpl->imageItem = nullptr;
    m_widget->pimpl->angle=0;
    m_widget->pimpl->controlsFrame->setVisible(false);
    m_widget->pimpl->itemGroup=m_widget->pimpl->scene->createItemGroup(QList<QGraphicsItem *>{});
    m_widget->pimpl->view->setItemGroup(m_widget->pimpl->itemGroup);
    m_widget->pimpl->zoom->setFitItem(nullptr);

    auto px=originalImage();
    if (px.isNull())
    {
        return;
    }
    px.setDevicePixelRatio(1.0);
    m_widget->pimpl->controlsFrame->setVisible(true);

    m_widget->pimpl->imageItem = m_widget->pimpl->scene->addPixmap(px);
    // addPixmap() defaults to Qt::FastTransformation (nearest-neighbour); QGraphicsPixmapItem::
    // paint() sets/clears QPainter::SmoothPixmapTransform straight from this flag, so the view's
    // own render hints cannot override it -- without this a downscaled image (fitted below, or
    // zoomed out) is drawn jagged. Same fix as ImageViewer's identical setTransformationMode() call.
    m_widget->pimpl->imageItem->setTransformationMode(Qt::SmoothTransformation);
    m_widget->pimpl->scene->setSceneRect(m_widget->pimpl->imageItem->boundingRect());
    auto viewRect=m_widget->pimpl->view->rect();

    // qDebug() << " SimpleImageEditor::doLoadImage() size=" << px.size()
    //                    << " viewRect="<<viewRect
    //                    << " imageBoundingRect="<<m_widget->pimpl->imageItem->boundingRect()
    //                    << " sceneRect="<<m_widget->pimpl->scene->sceneRect()
    //                    << " pixmapRatio=" << px.devicePixelRatio();

    if (px.width()>viewRect.width() || px.height() > viewRect.height())
    {
        // sceneBoundingRect(), not fitInView(imageItem): the latter fits the item's shape(), which
        // for a QGraphicsPixmapItem is MaskShape by default -- only the opaque pixels -- so an
        // image with a transparent border was fitted by its opaque part and spilled past the
        // viewport. Same fix as GraphicsViewZoom::fitToItem().
        m_widget->pimpl->view->fitInView(m_widget->pimpl->imageItem->sceneBoundingRect(), Qt::KeepAspectRatio);
    }

    m_widget->pimpl->itemGroup->addToGroup(m_widget->pimpl->imageItem);
    m_widget->pimpl->zoom->setFitItem(m_widget->pimpl->itemGroup);

    resetCropper();
}

//--------------------------------------------------------------------------

void SimpleImageEditor::updateFilenameState()
{
    doUpdateFilenameState();
}

//--------------------------------------------------------------------------

void SimpleImageEditor::doUpdateFilenameState()
{
    m_widget->pimpl->fileBrowserFrame->setEnabled(isFilenameEditable());
    m_widget->pimpl->fileBrowserFrame->setVisible(isFilenameVisible());
}

//--------------------------------------------------------------------------

QPixmap SimpleImageEditor::editedImage()
{
    if (m_widget->pimpl->imageItem==nullptr)
    {
        return QPixmap{};
    }

    QRectF croppedRect;
    if (m_widget->pimpl->cropperItem!=nullptr)
    {
        auto items=m_widget->pimpl->scene->items();
        for (qsizetype i=0; i<items.count();i++)
        {
            auto* item=items.at(i);
            if (item->type()==CropRectItem::Type)
            {
                auto cropper=qgraphicsitem_cast<CropRectItem*>(item);
                croppedRect=cropper->getCropAreaCoordinates();
                break;
            }
        }

        if (!croppedRect.isValid())
        {
            return QPixmap{};
        }
    }
    else
    {
        croppedRect=m_widget->pimpl->itemGroup->sceneBoundingRect();
    }

    if (m_widget->pimpl->cropperItem!=nullptr)
    {
        m_widget->pimpl->cropperItem->setVisible(false);
    }

    // At extreme zoom, croppedRect (the scene-space projection of the crop frame/rect) can shrink to
    // under a device pixel -- floor it to 1x1 rather than construct a null QPixmap.
    auto px=QPixmap{qMax(1,static_cast<int>(croppedRect.width())),qMax(1,static_cast<int>(croppedRect.height()))};
    // A size-constructed QPixmap is uninitialised and opaque; QGraphicsScene::render() never
    // clears its target (no scene background brush is set), so without this fill every
    // transparent pixel of the source image keeps the opaque backing store -- a transparent PNG
    // comes out with a solid background. fill() with a non-opaque colour is also what promotes
    // the pixmap to an alpha-capable format, so toImage()/PNG encode downstream keep the alpha
    // channel.
    px.fill(Qt::transparent);
    QPainter painter;
    painter.begin(&px);
    painter.setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);
    m_widget->pimpl->scene->render(&painter,px.rect(),croppedRect);
    painter.end();

    if (m_widget->pimpl->cropperItem!=nullptr)
    {
        m_widget->pimpl->cropperItem->setVisible(true);
    }

#if 0
    auto viewRect=m_widget->pimpl->view->mapFromScene(croppedRect).boundingRect();
    auto transform = m_widget->pimpl->view->transform();
    auto scale_x = qSqrt(transform.m11() * transform.m11() + transform.m12() * transform.m12());
    qDebug() << "SimpleImageEditor::editedImage() croppedRect=" << croppedRect
                       << " viewRect=" << viewRect << " sceneRect=" << m_widget->pimpl->view->sceneRect()
                       << " px.size()" << px.size() << " isScaling()" << m_widget->pimpl->view->transform().isScaling()
                       << " isRotating="<<m_widget->pimpl->view->transform().isRotating()
                       << " scale_x="<<scale_x;
#endif

    if (maximumImageSize().isValid())
    {
        if (px.width()>maximumImageSize().width())
        {
            px=px.scaledToWidth(maximumImageSize().width(),Qt::SmoothTransformation);
        }
        if (px.height()>maximumImageSize().height())
        {
            px=px.scaledToHeight(maximumImageSize().height(),Qt::SmoothTransformation);
        }
    }

    return px;
}

//--------------------------------------------------------------------------

void SimpleImageEditor::destroyCropper()
{
    if (m_widget->pimpl->cropperItem!=nullptr)
    {
        m_widget->pimpl->view->setCropper(nullptr);
        m_widget->pimpl->scene->removeItem(m_widget->pimpl->cropperItem);
        delete m_widget->pimpl->cropperItem;
        m_widget->pimpl->cropperItem=nullptr;

        updateZoomLimitsForCropper();
    }
}

//--------------------------------------------------------------------------

void SimpleImageEditor::resetCropper()
{
    if (!isCropEnabled() || m_widget->pimpl->imageItem==nullptr || m_widget->pimpl->view->isFreeHandDrawEnabled())
    {
        return;
    }

    destroyCropper();

    m_widget->pimpl->cropperItem = new CropRectItem(m_widget->pimpl->view,m_widget->pimpl->imageItem);
    m_widget->pimpl->scene->addItem(m_widget->pimpl->cropperItem);
    m_widget->pimpl->cropperItem->setFixedOnScreen(cropFrameMode()==CropFrameMode::FixedOnScreen);
    // Before any setter/init() call below that triggers adjustCropRect() -- see
    // setLimitToVisibleArea()'s own doc: while zoomed in, the crop rect must be derived from the
    // full image bounds, not intersected with whatever sliver of the image the current pan/zoom
    // happens to have on screen. Legacy (scale-with-image) mode only -- ignored in fixed-on-screen
    // mode, which derives its seed from the viewport instead (see CropRectItem::adjustViewportFrame()).
    m_widget->pimpl->cropperItem->setLimitToVisibleArea(!m_widget->pimpl->zoom->isZoomed());
    m_widget->pimpl->cropperItem->setKeepAspectRatio(keepAspectRatio());
    m_widget->pimpl->cropperItem->setSquare(isSquareCrop());
    m_widget->pimpl->cropperItem->setEllipse(isEllipseCropPreview());
    m_widget->pimpl->cropperItem->setMinimumImageSize(minimumImageSize());
    m_widget->pimpl->cropperItem->init();

    m_widget->pimpl->view->setCropper(m_widget->pimpl->cropperItem);
    connect(
        m_widget->pimpl->cropperItem,
        &CropRectItem::frameChanged,
        this,
        &SimpleImageEditor::updateZoomLimitsForCropper
    );

    updateZoomLimitsForCropper();
}

//--------------------------------------------------------------------------

void SimpleImageEditor::updateZoomLimitsForCropper()
{
    if (m_widget->pimpl->cropperItem!=nullptr && cropFrameMode()==CropFrameMode::FixedOnScreen)
    {
        m_widget->pimpl->zoom->setCoverRect(m_widget->pimpl->cropperItem->viewportFrame());
    }
    else
    {
        m_widget->pimpl->zoom->setCoverRect(QRectF{});
    }
    m_widget->pimpl->zoom->reapplyLimits();
    updateViewBounds();
}

//--------------------------------------------------------------------------

void SimpleImageEditor::updateViewBounds()
{
    auto* view=m_widget->pimpl->view;
    if (view==nullptr)
    {
        return;
    }

    auto* itemGroup=m_widget->pimpl->itemGroup;
    auto* cropper=m_widget->pimpl->cropperItem;
    if (cropFrameMode()!=CropFrameMode::FixedOnScreen || cropper==nullptr || itemGroup==nullptr
        || view->viewport()==nullptr)
    {
        // No frame to protect (legacy mode, or crop disabled) -- fall back to the view's default of
        // tracking the scene's own sceneRect(), same as before this feature existed.
        view->setSceneRect(QRectF{});
        return;
    }

    auto imageSceneRect=itemGroup->sceneBoundingRect();
    auto frame=cropper->viewportFrame();
    auto s=m_widget->pimpl->zoom->currentScale();
    if (imageSceneRect.isEmpty() || frame.isEmpty() || qFuzzyIsNull(s))
    {
        view->setSceneRect(QRectF{});
        return;
    }

    QRectF viewportRect(view->viewport()->rect());

    // Expand the image's own scene rect outward by the (scene-unit) margin between the frame and
    // the viewport edges, so QGraphicsView's native scrollbar clamping -- which always keeps this
    // EXPANDED rect covering the viewport -- keeps the unexpanded image covering the frame instead.
    auto marginLeft=(frame.left()-viewportRect.left())/s;
    auto marginTop=(frame.top()-viewportRect.top())/s;
    auto marginRight=(viewportRect.right()-frame.right())/s;
    auto marginBottom=(viewportRect.bottom()-frame.bottom())/s;

    view->setSceneRect(imageSceneRect.adjusted(-marginLeft,-marginTop,marginRight,marginBottom));
}

//--------------------------------------------------------------------------

void SimpleImageEditor::resetCropperOrKeepFrame()
{
    if (m_widget->pimpl->cropperItem!=nullptr && cropFrameMode()==CropFrameMode::FixedOnScreen)
    {
        m_widget->pimpl->cropperItem->syncToView();
        updateZoomLimitsForCropper();
    }
    else
    {
        resetCropper();
    }
}

//--------------------------------------------------------------------------

void SimpleImageEditor::applyRotation(int delta)
{
    auto* p=m_widget->pimpl.get();
    if (p->imageItem==nullptr)
    {
        return;
    }

    auto* view=p->view;
    auto* cropper=p->cropperItem;
    const bool keepFrame=cropper!=nullptr
                         && cropFrameMode()==CropFrameMode::FixedOnScreen
                         && !cropper->viewportFrame().isEmpty()
                         && view->viewport()!=nullptr;

    // The selection is remembered in the group's own (pre-rotation) coordinates so it can be
    // carried through the rotation below.
    QRectF frame;
    QRectF selectionLocal;
    if (keepFrame)
    {
        frame=cropper->viewportFrame();
        selectionLocal=p->itemGroup->sceneTransform().inverted().mapRect(cropper->getCropAreaCoordinates());
    }

    auto r=p->itemGroup->boundingRect();
    p->angle+=delta;
    p->itemGroup->setTransformOriginPoint(r.center());
    p->itemGroup->setRotation(p->angle);

    // The scene rect was fixed to the unrotated image at load -- without this, the default view
    // bounds (crop off / legacy mode) would no longer cover the rotated image.
    p->scene->setSceneRect(p->imageItem->sceneBoundingRect());

    if (!keepFrame)
    {
        if (!p->zoom->isUserZoomed())
        {
            p->zoom->fitToItem();
        }
        resetCropperOrKeepFrame();
        return;
    }

    // Fixed-on-screen frame: rotate the frame together with the image (width/height swap, same
    // centre), so a frame that matched the whole image still matches it. The frame must also follow
    // every change of the view scale made here, so it keeps the same proportion to the image:
    //  - a swapped frame that no longer fits the viewport is shrunk, and the view zoomed out by the
    //    same factor (k);
    //  - the zoom floor (image fit) may then pull the view back IN -- e.g. the second of two
    //    successive rotations, when the image is landscape again and its fit scale is larger than
    //    the shrunk scale left over from the first one. Measured below as the total scale ratio, so
    //    the frame grows back with the image instead of staying small.
    const QRectF viewportRect(view->viewport()->rect());
    QSizeF newSize(frame.height(),frame.width());
    qreal k=1.0;
    if (newSize.width()>viewportRect.width() || newSize.height()>viewportRect.height())
    {
        k=std::min(viewportRect.width()/newSize.width(),viewportRect.height()/newSize.height());
    }

    // Cover floor of the OLD frame must not take part in the clamp below.
    const auto scaleBefore=p->zoom->currentScale();
    p->zoom->setCoverRect(QRectF{});
    if (k<1.0)
    {
        view->scale(k,k);
    }
    p->zoom->reapplyLimits();
    const auto scaleAfter=p->zoom->currentScale();
    const auto totalFactor=qFuzzyIsNull(scaleBefore) ? 1.0 : scaleAfter/scaleBefore;

    QRectF newFrame(QPointF{0,0},newSize*totalFactor);
    newFrame.moveCenter(frame.center());

    cropper->syncImageBounds();
    cropper->setViewportFrame(newFrame);
    // Explicit as well: frameChanged() is not emitted when the frame did not move (square crop).
    updateZoomLimitsForCropper();

    // Bring the rotated selection to where the frame now is.
    auto selectionCentre=p->itemGroup->sceneTransform().mapRect(selectionLocal).center();
    auto delta2=view->viewportTransform().map(selectionCentre)-cropper->viewportFrame().center();
    if (view->horizontalScrollBar()!=nullptr)
    {
        view->horizontalScrollBar()->setValue(view->horizontalScrollBar()->value()+qRound(delta2.x()));
    }
    if (view->verticalScrollBar()!=nullptr)
    {
        view->verticalScrollBar()->setValue(view->verticalScrollBar()->value()+qRound(delta2.y()));
    }
    cropper->syncToView();
    cropper->update();
}

//--------------------------------------------------------------------------

void SimpleImageEditor::rotate()
{
    applyRotation(-90);
}

//--------------------------------------------------------------------------

void SimpleImageEditor::rotateClockwise()
{
    applyRotation(90);
}

//--------------------------------------------------------------------------

void SimpleImageEditor::flipHorizontal()
{
    if (m_widget->pimpl->imageItem==nullptr)
    {
        return;
    }
    QTransform transform = m_widget->pimpl->itemGroup->transform();
    QPointF center = m_widget->pimpl->itemGroup->mapToScene(m_widget->pimpl->itemGroup->boundingRect().center());
    transform.translate(center.x(), center.y());
    transform.scale(-1, 1);
    transform.translate(-center.x(), -center.y());
    m_widget->pimpl->itemGroup->setTransform(transform);
    resetCropperOrKeepFrame();
}

//--------------------------------------------------------------------------

void SimpleImageEditor::flipVertical()
{
    if (m_widget->pimpl->imageItem==nullptr)
    {
        return;
    }
    QTransform transform = m_widget->pimpl->itemGroup->transform();
    QPointF center = m_widget->pimpl->itemGroup->mapToScene(m_widget->pimpl->itemGroup->boundingRect().center());
    transform.translate(center.x(), center.y());
    transform.scale(1, -1);
    transform.translate(-center.x(), -center.y());
    m_widget->pimpl->itemGroup->setTransform(transform);
    resetCropperOrKeepFrame();
}

//--------------------------------------------------------------------------

void SimpleImageEditor::zoomIn()
{
    if (m_widget->pimpl->imageItem==nullptr)
    {
        return;
    }

    m_widget->pimpl->zoom->zoomIn();
    refreshCropperForViewChange();
}

//--------------------------------------------------------------------------

void SimpleImageEditor::zoomOut()
{
    if (m_widget->pimpl->imageItem==nullptr)
    {
        return;
    }

    m_widget->pimpl->zoom->zoomOut();
    refreshCropperForViewChange();
}

//--------------------------------------------------------------------------

void SimpleImageEditor::refreshCropperForViewChange()
{
    // Legacy mode: the crop rect lives in imageItem-group coordinates, so it stays glued to the
    // image under any view-level (purely visual) zoom/pan -- CropRectItem::paint()/getHandleType()
    // already re-derive handle/border sizes from the view's scale (see imagecropper.cpp), so a
    // repaint is all that's needed here. Fixed-on-screen mode: the frame's viewport rectangle is
    // authoritative and unchanged by a pure zoom/pan, so syncToView() re-derives its scene-space
    // projection from it, and updateViewBounds() re-derives the pan bounds (they depend on the
    // current scale). Either way, resetCropper() (destroy + recreate) is deliberately NOT called --
    // that used to run on every zoomIn()/zoomOut() and threw away the user's crop selection on
    // every step, which is the bug this replaces.
    if (m_widget->pimpl->cropperItem!=nullptr)
    {
        m_widget->pimpl->cropperItem->syncToView();
        m_widget->pimpl->cropperItem->update();
    }
    if (cropFrameMode()==CropFrameMode::FixedOnScreen)
    {
        updateViewBounds();
    }
}

//--------------------------------------------------------------------------

void SimpleImageEditor::setFreeHandDrawMode(bool enable)
{
    m_widget->pimpl->view->setFreeHandDrawEnabled(enable);

    m_widget->pimpl->freeHandDraw->blockSignals(true);
    m_widget->pimpl->freeHandDraw->setChecked(enable);
    m_widget->pimpl->freeHandDraw->setEnabled(!enable);
    m_widget->pimpl->freeHandDraw->blockSignals(false);

    m_widget->pimpl->freeHandDrawFrame->setVisible(enable);

    if (enable)
    {
        if (m_widget->pimpl->cropperItem!=nullptr)
        {
            m_widget->pimpl->cropperItem->setVisible(false);
        }
    }
    else
    {
        resetCropper();
    }
}

//--------------------------------------------------------------------------

void SimpleImageEditor::acceptFreeHandDraw()
{
    m_widget->pimpl->view->acceptHandDraw();
    setFreeHandDrawMode(false);
}

//--------------------------------------------------------------------------

void SimpleImageEditor::cancelFreeHandDraw()
{
    m_widget->pimpl->view->cancelHandDraw();
    setFreeHandDrawMode(false);
}

//--------------------------------------------------------------------------

}
