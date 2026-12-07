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

/** @file demo/revealoverlay/main.cpp
*
*  Demo application of RevealOverlay and RevealBadge.
*
*/

/****************************************************************************/

#include <cmath>
#include <memory>

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QElapsedTimer>
#include <QFrame>
#include <QLabel>
#include <QLineEdit>
#include <QMainWindow>
#include <QPushButton>
#include <QSpinBox>
#include <QTimer>

#include <uise/desktop/revealbadge.hpp>
#include <uise/desktop/revealoverlay.hpp>
#include <uise/desktop/style.hpp>
#include <uise/desktop/utils/layout.hpp>

using namespace UISE_DESKTOP_NAMESPACE;

namespace {

enum class Protection
{
    EndToEnd,
    EndToEndOnDevice,
    None
};

// What the real chat page does: a badge only for a protected chat, a plain sheet otherwise.
RevealBadge* makeBadge(Protection protection)
{
    if (protection==Protection::None)
    {
        return nullptr;
    }

    auto* badge=new RevealBadge();
    badge->setIcon(QStringLiteral("shieldLock"));
    badge->addCheckItem(QStringLiteral("End-to-end encrypted"));
    if (protection==Protection::EndToEndOnDevice)
    {
        badge->addCheckItem(QStringLiteral("Kept on this device only"));
    }
    return badge;
}

bool isDark()
{
    return Style::instance().styleSheetMode()==Style::StyleSheetMode::Dark;
}

// The same colours as the real chat view, see resources/style/{light,dark}/chat.qss, so the
// effects are seen against what they will cover in the application.
void styleMessagesArea(QWidget* area)
{
    if (isDark())
    {
        area->setStyleSheet(QStringLiteral(
            "QFrame#messagesArea { background-color: #28282a;"
            " background-image: url(\":/uise/desktop/style/dark/chat_background.png\"); background-repeat: repeat-xy; }"));
    }
    else
    {
        area->setStyleSheet(QStringLiteral(
            "QFrame#messagesArea { background-color: #A5C6D7;"
            " background-image: url(\":/uise/desktop/style/light/noisy-texture-100x100-o3-d13-c-A5C6D7-t1.png\");"
            " background-repeat: repeat-xy; }"));
    }
}

void styleBubble(QLabel* bubble)
{
    const bool mine=bubble->property("mine").toBool();
    const bool dark=isDark();
    QString background;
    if (dark)
    {
        background=mine ? QStringLiteral("#355872") : QStringLiteral("#2d323b");
    }
    else
    {
        background=mine ? QStringLiteral("#DEEFFB") : QStringLiteral("#F9FAFB");
    }
    const QString text=dark ? QStringLiteral("#E3E8F2") : QStringLiteral("#1F2933");
    bubble->setStyleSheet(QStringLiteral(
        "QLabel { background-color: %1; color: %2; border-radius: 10px; padding: 8px 12px; }")
            .arg(background,text));
}

QLabel* makeBubble(const QString& text, bool mine, QWidget* parent)
{
    auto* bubble=new QLabel(text,parent);
    bubble->setWordWrap(true);
    bubble->setMaximumWidth(380);
    bubble->setProperty("mine",mine);
    styleBubble(bubble);
    return bubble;
}

// Blocks the event loop for ms, the way a real page does while it builds and lays out rows.
void blockGui(int ms)
{
    QElapsedTimer timer;
    timer.start();
    while (timer.elapsed()<ms)
    {
    }
}

}

//--------------------------------------------------------------------------

int main(int argc, char *argv[])
{
    QApplication app(argc,argv);

    Style::instance().applyStyleSheet();

    // Style starts in StyleSheetMode::Auto (OS-detected). Lock that in as an explicit mode right
    // away, so the theme toggle below always flips on its first click.
    Style::instance().setStyleSheetMode(
        Style::instance().isDarkTheme() ? Style::StyleSheetMode::Dark : Style::StyleSheetMode::Light
    );

    QMainWindow w;

    auto* central=new QFrame();
    auto* rootLayout=Layout::vertical(central,false);
    rootLayout->setContentsMargins(12,12,12,12);
    rootLayout->setSpacing(8);

    auto* introLabel=new QLabel(QStringLiteral(
        "Press \"Open chat\": the messages area is covered by a sheet with the protection badge while a fake "
        "load runs, then the messages are revealed with the selected effect. \"Play all effects\" runs the four "
        "one after another. The header and the composer stay usable the whole time."));
    introLabel->setWordWrap(true);
    rootLayout->addWidget(introLabel);

    // --- the mock chat page: header, messages area (covered by the overlay), composer ---

    auto* chatPage=new QFrame();
    chatPage->setObjectName("chatPage");
    chatPage->setMinimumHeight(520);
    chatPage->setStyleSheet(QStringLiteral(
        "QFrame#chatPage { border: 1px solid #999999; border-radius: 8px; background-color: palette(base); }"));
    auto* pageLayout=Layout::vertical(chatPage);

    auto* header=new QFrame(chatPage);
    header->setObjectName("mockHeader");
    header->setStyleSheet(QStringLiteral("QFrame#mockHeader { border-bottom: 1px solid #999999; }"));
    auto* headerLayout=Layout::horizontal(header);
    headerLayout->setContentsMargins(12,8,12,8);
    headerLayout->setSpacing(10);
    auto* avatar=new QLabel(QStringLiteral("A"),header);
    avatar->setFixedSize(36,36);
    avatar->setAlignment(Qt::AlignCenter);
    avatar->setStyleSheet(QStringLiteral("background-color: #6C8EBF; color: white; border-radius: 18px; font-weight: bold;"));
    headerLayout->addWidget(avatar);
    auto* title=new QLabel(QStringLiteral("Alice"),header);
    title->setStyleSheet(QStringLiteral("font-weight: bold; font-size: 15px;"));
    headerLayout->addWidget(title);
    headerLayout->addStretch(1);
    auto* headerButton=new QPushButton(QStringLiteral("Header button"),header);
    headerLayout->addWidget(headerButton);
    pageLayout->addWidget(header);

    auto* messagesArea=new QFrame(chatPage);
    messagesArea->setObjectName("messagesArea");
    styleMessagesArea(messagesArea);
    auto* messagesLayout=Layout::vertical(messagesArea);
    messagesLayout->setContentsMargins(12,12,12,12);
    messagesLayout->setSpacing(8);
    pageLayout->addWidget(messagesArea,1);

    auto* composer=new QFrame(chatPage);
    auto* composerLayout=Layout::horizontal(composer);
    composerLayout->setContentsMargins(12,8,12,8);
    composerLayout->setSpacing(8);
    auto* composerEdit=new QLineEdit(composer);
    composerEdit->setPlaceholderText(QStringLiteral("Type a message (the composer is not covered)"));
    composerLayout->addWidget(composerEdit,1);
    auto* sendButton=new QPushButton(QStringLiteral("Send"),composer);
    composerLayout->addWidget(sendButton);
    pageLayout->addWidget(composer);

    rootLayout->addWidget(chatPage,1);

    // the whole integration of a consumer: install on the area to cover
    auto* overlay=RevealOverlay::install(messagesArea);

    // --- controls ---

    auto* controlsFrame=new QFrame();
    auto* controlsLayout=Layout::horizontal(controlsFrame);
    controlsLayout->setSpacing(8);
    rootLayout->addWidget(controlsFrame);

    controlsLayout->addWidget(new QLabel(QStringLiteral("Effect:")));
    auto* effectCombo=new QComboBox();
    effectCombo->addItem(QStringLiteral("Seal & lift"),static_cast<int>(RevealOverlay::Effect::Seal));
    effectCombo->addItem(QStringLiteral("Iris from the shield"),static_cast<int>(RevealOverlay::Effect::Iris));
    effectCombo->addItem(QStringLiteral("Cipher dissolve"),static_cast<int>(RevealOverlay::Effect::Dissolve));
    effectCombo->addItem(QStringLiteral("Curtain"),static_cast<int>(RevealOverlay::Effect::Curtain));
    // start with the overlay's own default, applyParams() pushes the combo's value into the overlay
    effectCombo->setCurrentIndex(effectCombo->findData(static_cast<int>(overlay->effect())));
    controlsLayout->addWidget(effectCombo);

    controlsLayout->addWidget(new QLabel(QStringLiteral("Protection:")));
    auto* protectionCombo=new QComboBox();
    protectionCombo->addItem(QStringLiteral("End-to-end"),static_cast<int>(Protection::EndToEnd));
    protectionCombo->addItem(QStringLiteral("End-to-end + on device"),static_cast<int>(Protection::EndToEndOnDevice));
    protectionCombo->addItem(QStringLiteral("Unencrypted (plain sheet)"),static_cast<int>(Protection::None));
    controlsLayout->addWidget(protectionCombo);

    auto* busyCheck=new QCheckBox(QStringLiteral("Busy GUI after load"));
    busyCheck->setToolTip(QStringLiteral(
        "Blocks the event loop in a few 30-40 ms slices during the reveal, the way a real page does right after "
        "it has built its rows, to see how each effect copes with dropped frames."));
    controlsLayout->addWidget(busyCheck);

    auto* centeredCheck=new QCheckBox(QStringLiteral("Centred badge"));
    centeredCheck->setToolTip(QStringLiteral(
        "The badge in the middle of the overlay, as on a cover of a whole window (the app opening), instead of near the top."));
    controlsLayout->addWidget(centeredCheck);

    controlsLayout->addStretch(1);

    auto* timingFrame=new QFrame();
    auto* timingLayout=Layout::horizontal(timingFrame);
    timingLayout->setSpacing(8);
    rootLayout->addWidget(timingFrame);

    auto addSpin=[timingLayout](const QString& label, int max, int step, int value)
    {
        timingLayout->addWidget(new QLabel(label));
        auto* spin=new QSpinBox();
        spin->setRange(0,max);
        spin->setSingleStep(step);
        spin->setValue(value);
        timingLayout->addWidget(spin);
        return spin;
    };

    // long enough by default for the busy phase of the dissolve to show (it starts after intro + delay)
    auto* loadSpin=addSpin(QStringLiteral("Load, ms:"),10000,100,2500);
    auto* introSpin=addSpin(QStringLiteral("Intro, ms:"),3000,50,overlay->introDurationMs());
    auto* holdSpin=addSpin(QStringLiteral("Min closed, ms:"),5000,50,overlay->minClosedMs());
    auto* revealSpin=addSpin(QStringLiteral("Reveal, ms:"),5000,50,overlay->revealDurationMs());

    timingLayout->addStretch(1);

    // The busy phase of the cipher dissolve: cells "decrypting" while the load is still running.
    auto* busyFrame=new QFrame();
    auto* busyLayout=Layout::horizontal(busyFrame);
    busyLayout->setSpacing(8);
    rootLayout->addWidget(busyFrame);
    busyLayout->addWidget(new QLabel(QStringLiteral("Busy phase (dissolve):")));

    auto addBusySpin=[busyLayout](const QString& label, int max, int step, int value, const QString& tooltip)
    {
        auto* title=new QLabel(label);
        title->setToolTip(tooltip);
        busyLayout->addWidget(title);
        auto* spin=new QSpinBox();
        spin->setRange(0,max);
        spin->setSingleStep(step);
        spin->setValue(value);
        spin->setToolTip(tooltip);
        busyLayout->addWidget(spin);
        return spin;
    };

    auto* densitySpin=addBusySpin(QStringLiteral("Lit cells, %:"),30,1,static_cast<int>(std::lround(overlay->busyDensity()*100.0)),
        QStringLiteral("Share of the cells lit at a time; 0 turns the busy phase off."));
    auto* shrinkSpin=addBusySpin(QStringLiteral("Cell shrink, %:"),100,5,static_cast<int>(std::lround(overlay->busyCellShrink()*100.0)),
        QStringLiteral("How far a lit cell shrinks at its peak, so the content area shows through; 0 keeps the sheet whole."));
    auto* busyDelaySpin=addBusySpin(QStringLiteral("Delay, ms:"),3000,50,overlay->busyDelayMs(),
        QStringLiteral("The busy phase starts this long after the intro: a fast load never sees it."));
    auto* lifeSpin=addBusySpin(QStringLiteral("Cell life, ms:"),3000,30,overlay->busyCellLifeMs(),
        QStringLiteral("How long one cell stays lit."));
    auto* tickSpin=addBusySpin(QStringLiteral("Step, ms:"),500,10,overlay->busyTickMs(),
        QStringLiteral("One step of the busy phase; only the changed cells repaint."));
    tickSpin->setMinimum(16);

    busyLayout->addStretch(1);

    // The ambient of the closed sheet: what moves while the overlay waits for the content, any effect.
    auto* ambientFrame=new QFrame();
    auto* ambientLayout=Layout::horizontal(ambientFrame);
    ambientLayout->setSpacing(8);
    rootLayout->addWidget(ambientFrame);
    ambientLayout->addWidget(new QLabel(QStringLiteral("Ambient:")));
    auto* ambientCombo=new QComboBox();
    ambientCombo->addItem(QStringLiteral("None (still sheet)"),static_cast<int>(RevealOverlay::Ambient::None));
    ambientCombo->addItem(QStringLiteral("Aurora drift"),static_cast<int>(RevealOverlay::Ambient::Aurora));
    ambientCombo->setCurrentIndex(ambientCombo->findData(static_cast<int>(overlay->ambient())));
    ambientLayout->addWidget(ambientCombo);

    auto addAmbientSpin=[ambientLayout](const QString& label, int min, int max, int step, int value, const QString& tooltip)
    {
        auto* title=new QLabel(label);
        title->setToolTip(tooltip);
        ambientLayout->addWidget(title);
        auto* spin=new QSpinBox();
        spin->setRange(min,max);
        spin->setSingleStep(step);
        spin->setValue(value);
        spin->setToolTip(tooltip);
        ambientLayout->addWidget(spin);
        return spin;
    };

    auto* auroraPeriodSpin=addAmbientSpin(QStringLiteral("Period, ms:"),500,30000,500,overlay->auroraPeriodMs(),
        QStringLiteral("One loop of the drift: shorter moves faster."));
    auto* auroraSizeSpin=addAmbientSpin(QStringLiteral("Blob size, %:"),10,200,5,static_cast<int>(std::lround(overlay->auroraBlobSize()*100.0)),
        QStringLiteral("Diameter of a blob as a share of the larger side of the overlay."));
    auto* auroraFrameSpin=addAmbientSpin(QStringLiteral("Frame, ms:"),10,200,1,overlay->auroraFrameMs(),
        QStringLiteral("One frame of the aurora; each frame is one pass over the overlay."));

    auto* progressCheck=new QCheckBox(QStringLiteral("Progress bar"));
    progressCheck->setToolTip(QStringLiteral(
        "A striped bar under the badge whose fill creeps towards 90% and completes before the reveal."));
    progressCheck->setChecked(true);
    ambientLayout->addWidget(progressCheck);
    auto* progressTauSpin=addAmbientSpin(QStringLiteral("Fill tau, ms:"),50,10000,100,overlay->progressFillTauMs(),
        QStringLiteral("Time constant of the fill: about half way after it, then slower and slower towards 90%."));

    ambientLayout->addStretch(1);

    auto* actionsFrame=new QFrame();
    auto* actionsLayout=Layout::horizontal(actionsFrame);
    actionsLayout->setSpacing(8);
    rootLayout->addWidget(actionsFrame);

    auto* openButton=new QPushButton(QStringLiteral("Open chat"));
    actionsLayout->addWidget(openButton);
    auto* playAllButton=new QPushButton(QStringLiteral("Play all effects"));
    actionsLayout->addWidget(playAllButton);
    auto* stepButton=new QPushButton(QStringLiteral("Next step + GUI block"));
    stepButton->setToolTip(QStringLiteral(
        "While loading: calm the busy phase, swap the badge for a second step and block the event loop for 1 s, "
        "the way the app opening does when the window builds its content after the data is open."));
    actionsLayout->addWidget(stepButton);
    auto* cancelButton=new QPushButton(QStringLiteral("Dismiss"));
    actionsLayout->addWidget(cancelButton);
    auto* themeButton=new QPushButton(QStringLiteral("Toggle light/dark"));
    actionsLayout->addWidget(themeButton);
    auto* statusLabel=new QLabel(QStringLiteral("Idle"));
    actionsLayout->addWidget(statusLabel,1);

    // --- behaviour ---

    // The effect and the timing values are plain properties: a repolish (theme toggle) re-applies
    // the timing values from QSS, so everything is pushed again from the controls whenever needed.
    auto applyParams=[=]()
    {
        overlay->setEffect(static_cast<RevealOverlay::Effect>(effectCombo->currentData().toInt()));
        overlay->setIntroDurationMs(introSpin->value());
        overlay->setMinClosedMs(holdSpin->value());
        overlay->setRevealDurationMs(revealSpin->value());
        overlay->setBusyDensity(densitySpin->value()/100.0);
        overlay->setBusyCellShrink(shrinkSpin->value()/100.0);
        overlay->setBusyDelayMs(busyDelaySpin->value());
        overlay->setBusyCellLifeMs(lifeSpin->value());
        overlay->setBusyTickMs(tickSpin->value());
        overlay->setBadgeCentered(centeredCheck->isChecked());
        overlay->setAmbient(static_cast<RevealOverlay::Ambient>(ambientCombo->currentData().toInt()));
        overlay->setAuroraPeriodMs(auroraPeriodSpin->value());
        overlay->setAuroraBlobSize(auroraSizeSpin->value()/100.0);
        overlay->setAuroraFrameMs(auroraFrameSpin->value());
        overlay->setProgressVisible(progressCheck->isChecked());
        overlay->setProgressFillTauMs(progressTauSpin->value());
    };

    auto fillMessages=[=]()
    {
        const char* texts[]={
            "Hi! Did the new build come through?",
            "Yes, it is on the server since the morning.",
            "Great. Which one should I test first?",
            "Start with the chat page: the first open should feel quick.",
            "On it.",
            "By the way, the header already shows who you are talking to.",
            "Right, and the lock is next to the name.",
            "Exactly. See you in the afternoon!"
        };
        bool mine=false;
        for (const char* text : texts)
        {
            auto* bubble=makeBubble(QString::fromUtf8(text),mine,messagesArea);
            messagesLayout->addWidget(bubble,0,mine ? Qt::AlignRight : Qt::AlignLeft);
            mine=!mine;
        }
        messagesLayout->addStretch(1);
    };

    auto clearMessages=[=]()
    {
        while (auto* item=messagesLayout->takeAt(0))
        {
            if (auto* widget=item->widget())
            {
                widget->deleteLater();
            }
            delete item;
        }
    };

    // >=0 while "Play all effects" runs: the index of the effect being played
    auto playAllIndex=std::make_shared<int>(-1);

    auto openChat=[=]()
    {
        applyParams();
        clearMessages();
        overlay->setBadge(makeBadge(static_cast<Protection>(protectionCombo->currentData().toInt())));
        overlay->showClosed();
        statusLabel->setText(QStringLiteral("Loading (%1)...").arg(effectCombo->currentText()));

        // The fake load. "Ready" here means what it means in the real page: the rows are built
        // and laid out, so open() is called one event-loop pass after they were added.
        QTimer::singleShot(loadSpin->value(),overlay,
            [=]()
            {
                fillMessages();
                QTimer::singleShot(0,overlay,[overlay](){overlay->open();});
            }
        );
    };

    QObject::connect(overlay,&RevealOverlay::opening,statusLabel,
        [=]()
        {
            statusLabel->setText(QStringLiteral("Revealing (%1)...").arg(effectCombo->currentText()));

            if (busyCheck->isChecked())
            {
                // a few stalls spread over the reveal, as after a real first load
                const int slices[][2]={{0,40},{70,35},{150,30},{260,35}};
                for (const auto& slice : slices)
                {
                    const int ms=slice[1];
                    QTimer::singleShot(slice[0],overlay,[ms](){blockGui(ms);});
                }
            }
        }
    );

    QObject::connect(overlay,&RevealOverlay::finished,statusLabel,
        [=]()
        {
            statusLabel->setText(QStringLiteral("Finished (%1)").arg(effectCombo->currentText()));

            if (*playAllIndex<0)
            {
                return;
            }
            *playAllIndex+=1;
            if (*playAllIndex>=effectCombo->count())
            {
                *playAllIndex=-1;
                return;
            }
            QTimer::singleShot(900,overlay,
                [=]()
                {
                    if (*playAllIndex<0)
                    {
                        return;
                    }
                    effectCombo->setCurrentIndex(*playAllIndex);
                    openChat();
                }
            );
        }
    );

    QObject::connect(openButton,&QPushButton::clicked,overlay,
        [=]()
        {
            *playAllIndex=-1;
            openChat();
        }
    );

    QObject::connect(playAllButton,&QPushButton::clicked,overlay,
        [=]()
        {
            *playAllIndex=0;
            effectCombo->setCurrentIndex(0);
            openChat();
        }
    );

    QObject::connect(stepButton,&QPushButton::clicked,overlay,
        [=]()
        {
            if (!overlay->isActive() || overlay->isOpening())
            {
                return;
            }
            overlay->calmBusy(400);
            auto* badge=new RevealBadge();
            badge->setIcon(QStringLiteral("lockOpen"));
            badge->addCheckItem(QStringLiteral("Opening your chats"),QStringLiteral("key"));
            overlay->setBadge(badge);
            // the calm frame must be on screen before the block
            overlay->repaint();
            statusLabel->setText(QStringLiteral("GUI blocked for 1 s..."));
            blockGui(1000);
        }
    );

    QObject::connect(cancelButton,&QPushButton::clicked,overlay,
        [=]()
        {
            *playAllIndex=-1;
            overlay->dismiss();
            statusLabel->setText(QStringLiteral("Dismissed"));
        }
    );

    QObject::connect(themeButton,&QPushButton::clicked,&w,
        [=]()
        {
            auto mode=Style::instance().styleSheetMode();
            auto newMode=(mode==Style::StyleSheetMode::Dark)
                            ? Style::StyleSheetMode::Light
                            : Style::StyleSheetMode::Dark;
            Style::instance().setStyleSheetMode(newMode);
            Style::instance().applyStyleSheet(true);
            applyParams();

            styleMessagesArea(messagesArea);
            const auto bubbles=messagesArea->findChildren<QLabel*>(QString{},Qt::FindDirectChildrenOnly);
            for (auto* bubble : bubbles)
            {
                styleBubble(bubble);
            }
        }
    );

    QObject::connect(effectCombo,&QComboBox::currentIndexChanged,overlay,[=](int){applyParams();});
    QObject::connect(ambientCombo,&QComboBox::currentIndexChanged,overlay,[=](int){applyParams();});
    QObject::connect(progressCheck,&QCheckBox::toggled,overlay,[=](bool){applyParams();});

    applyParams();
    fillMessages();

    w.setCentralWidget(central);
    w.resize(820,900);
    w.show();

    return app.exec();
}
