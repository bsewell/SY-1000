/****************************************************************************
**
** Copyright (C) 2007~2025 Colin Willcocks.
** Copyright (C) 2005~2007 Uco Mesdag.
** All rights reserved.
** This file is part of "SY-1000 FloorBoard".
**
** This program is free software; you can redistribute it and/or modify
** it under the terms of the GNU General Public License as published by
** the Free Software Foundation; either version 2 of the License, or
** (at your option) any later version.
**
** This program is distributed in the hope that it will be useful,
** but WITHOUT ANY WARRANTY; without even the implied warranty of
** MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
** GNU General Public License for more details.
**
** You should have received a copy of the GNU General Public License along
** with this program; if not, write to the Free Software Foundation, Inc.,
** 51 Franklin Street, Fifth Floor, Boston, MA 02110-1301 USA. 
**
****************************************************************************/

#include <QChar>
#include <QComboBox>
#include <QLabel>
#include <QPushButton>
#include "floorBoardDisplay.h"
#include "Preferences.h"
#include "preferencesDialog.h"
//#include "MidiTable.h"
#include "SysxIO.h"
#include "midiIO.h"
#include "appservices.h"
#include "renameWidget.h"
//#include "customRenameWidget.h"
#include "globalVariables.h"
#include <QTimer>
#include <QDebug>
//#include <QtTest/QtTest>

// Platform-dependent sleep routines.
#ifdef Q_OS_WIN
#include <windows.h>
#define SLEEP( milliseconds ) Sleep( (DWORD) milliseconds )
#else // Unix variants & Mac
#include <unistd.h>
#define SLEEP( milliseconds ) usleep( (unsigned long) (milliseconds * 1000.0) )
#endif

namespace {
bool hasSy1000IdentityReply(const QString& sysxMsg)
{
    const QString msg = sysxMsg.trimmed().toUpper();
    return msg.startsWith("F07E") && msg.contains(idReplyPatern.toUpper()) && msg.endsWith("F7");
}
}


floorBoardDisplay::floorBoardDisplay(QWidget *parent, QPoint pos)
    : QWidget(parent)
{
    Preferences *preferences = &AppServices::instance().preferences();
    bool ok;
    const double ratio = preferences->getPreferences("Window", "Scale", "ratio").toDouble(&ok);
    const double fratio = preferences->getPreferences("Window", "Font", "ratio").toDouble(&ok);
    QFont Mfont( "Roboto Condensed", 11*fratio, QFont::Normal);
    const int headerFontPointSize = qMax(11, int(11 * fratio));
    const int headerTitlePointSize = qMax(14, int(14 * fratio));
    const int headerTop = int(4 * ratio);
    const int headerHeight = int(40 * ratio);

    this->pos = pos;
    this->timer = new QTimer(this);
    this->patchLoadError = false;
    this->blinkCount = 0;
    this->currentBankPatchStr = "";

    // Set the display's own height so the layout has space to work with.
    this->setFixedHeight(headerHeight + 2 * headerTop);

    // --- Build all widgets (constructors still set initial geometry, layout overrides it) ---

    // Bank type label: "USER" or "PRESET"
    this->bankTypeLabel = new QLabel(this);
    this->bankTypeLabel->setAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    this->bankTypeLabel->setAttribute(Qt::WA_TranslucentBackground, true);
    QFont bankTypeFont("Roboto Condensed", headerFontPointSize, QFont::Bold);
    this->bankTypeLabel->setFont(bankTypeFont);
    this->bankTypeLabel->setStyleSheet("background: transparent; color: #33D6FF;");
    this->bankTypeLabel->setText("");
    this->bankTypeLabel->setFixedWidth(qRound(70 * ratio));

    // Hidden patchNumDisplay (kept for API compatibility)
    this->patchNumDisplay = new customDisplay(QRect(0, 0, 1, 1), this);
    this->patchNumDisplay->setFrameVisible(false);
    this->patchNumDisplay->setAttribute(Qt::WA_TranslucentBackground, true);
    this->patchNumDisplay->hide();

    // Combined patch display: "[U45-3]  BIG BALLAD"
    this->patchDisplay = new customDisplay(QRect(0, 0, qRound(340*ratio), headerHeight), this);
    this->patchDisplay->setMainObjectName("nameMain");
    this->patchDisplay->setSubObjectName("nameSub");
    this->patchDisplay->setFrameVisible(false);
    this->patchDisplay->setAttribute(Qt::WA_TranslucentBackground, true);
    this->patchDisplay->setMinimumWidth(qRound(200 * ratio));

    // Plain placeholder — the two-tone rendering happens via bankPatchTag /
    // patchNameTag below; customDisplay stays in the tree for legacy callers
    // but its width-fitting loop chokes on HTML, so we keep its text minimal.
    this->patchDisplay->setMainText(tr(""));
    this->patchDisplay->setSubText(tr(""));
    this->patchDisplay->hide();

    initPatch = new initPatchListMenu(QRect(0, 0, qRound(130*ratio), headerHeight), this);
    initPatch->setFont(Mfont);
    initPatch->setFlatMode(true);
    initPatch->setAttribute(Qt::WA_TranslucentBackground, true);
    initPatch->setMinimumWidth(qRound(130 * ratio));
    initPatch->setWhatsThis(tr("Clicking on this will load a patch from a predefined selection.<br>patches place in the init_patches folder will appear in this list at the start of the next session."));

    // Rename overlay — positioned on top of patchDisplay in resizeEvent.
    this->nameEdit = new renameWidget(this);
    this->nameEdit->setWhatsThis(tr("Clicking on this will open<br>a text dialog window<br>allowing user text input."));

    this->writeDialog = new patchWriteDialog();
    this->writeDialog->hide();

    this->tuner_Button = new customPanelButton(tr("Tuner"), false, QPoint(0, 0), this, ":/images/switch.png");
    this->tuner_Button->setBackgroundVisible(false);
    this->tuner_Button->setLabelPointSize(headerFontPointSize);

    this->setup_Button = new customPanelButton(tr("Input"), false, QPoint(0, 0), this, ":/images/switch.png");
    this->setup_Button->setBackgroundVisible(false);
    this->setup_Button->setLabelPointSize(headerFontPointSize);

    this->connectButton = new customButton(tr("Connect"), false, QPoint(0, 0), this, ":/images/greenledbutton.png");
    this->connectButton->setBackgroundVisible(false);
    this->connectButton->setLabelPointSize(headerFontPointSize);

    this->writeButton = new customButton(tr("Write"), false, QPoint(0, 0), this, ":/images/ledbutton.png");
    this->writeButton->setBackgroundVisible(false);
    this->writeButton->setLabelPointSize(headerFontPointSize);

    this->system_Button = new customPanelButton(tr("System"), false, QPoint(0, 0), this, ":/images/switch.png");
    this->system_Button->setBackgroundVisible(false);
    this->system_Button->setLabelPointSize(headerFontPointSize);

    this->pedal_Button = new customPanelButton(tr("Pedal"), false, QPoint(0, 0), this, ":/images/switch.png");
    this->pedal_Button->setBackgroundVisible(false);
    this->pedal_Button->setLabelPointSize(headerFontPointSize);

    this->assign1_Button = new customPanelButton(tr("Assign"), false, QPoint(0, 0), this, ":/images/switch.png");
    this->assign1_Button->setBackgroundVisible(false);
    this->assign1_Button->setLabelPointSize(headerFontPointSize);

    // SY-1000 device label
    this->deviceHeader = new QLabel(deviceType, this);
    QFont headerTitleFont("Roboto Condensed", headerTitlePointSize, QFont::Bold);
    this->deviceHeader->setFont(headerTitleFont);
    this->deviceHeader->setAlignment(Qt::AlignCenter);
    this->deviceHeader->setAttribute(Qt::WA_TranslucentBackground, true);
    this->deviceHeader->setStyleSheet("background: transparent; color: #AEEFFF;");
    const int headerW = qMax(qRound(95 * ratio), this->deviceHeader->fontMetrics().horizontalAdvance(deviceType) + qRound(14 * ratio));
    this->deviceHeader->setFixedWidth(headerW);

    // --- Layout ---
    QHBoxLayout *headerLayout = new QHBoxLayout(this);
    headerLayout->setContentsMargins(qRound(8 * ratio), headerTop, qRound(8 * ratio), headerTop);
    headerLayout->setSpacing(qRound(4 * ratio));

    // Left: patch info — Boss two-tone "[P01-1]  INIT PATCH".
    // Cyan bank/patch tag + white name, rendered as two regular QLabels (HTML
    // in customDisplay breaks its width-fit loop).
    this->bankTypeLabel->hide();
    headerLayout->addWidget(this->patchDisplay, 0, Qt::AlignVCenter);

    this->bankPatchTag = new QLabel("[P01-1]", this);
    this->bankPatchTag->setAttribute(Qt::WA_TranslucentBackground, true);
    this->bankPatchTag->setStyleSheet(QString(
        "background: transparent; color: #33D6FF; font-weight: 900; "
        "letter-spacing: 1px; font-size: %1px;")
        .arg(qMax(15, int(16 * fratio))));

    this->patchNameTag = new QLabel("INIT PATCH", this);
    this->patchNameTag->setAttribute(Qt::WA_TranslucentBackground, true);
    this->patchNameTag->setStyleSheet(QString(
        "background: transparent; color: #FFFFFF; font-weight: 900; "
        "letter-spacing: 1px; font-size: %1px;")
        .arg(qMax(15, int(16 * fratio))));

    headerLayout->addWidget(this->bankPatchTag, 0, Qt::AlignVCenter);
    headerLayout->addSpacing(qRound(8 * ratio));
    headerLayout->addWidget(this->patchNameTag, 0, Qt::AlignVCenter);

    // initPatch dropdown ("Quick load patches" placeholder) — hidden from view
    // but kept in the tree so existing signal/slot wiring continues to work.
    initPatch->hide();

    // GK badge + CTL/EXP pill — Boss positions these right of the patch name.
    // Rendered from scratch (no third-party assets) — italic "GK" in a bordered box.
    {
        const int gkW     = qRound(40 * ratio);
        const int gkH     = qRound(22 * ratio);
        const int pillW   = qRound(100 * ratio);
        const int pillH   = qRound(22 * ratio);

        QLabel *gkIcon = new QLabel("GK", this);
        gkIcon->setFixedSize(gkW, gkH);
        gkIcon->setAlignment(Qt::AlignCenter);
        gkIcon->setStyleSheet(QString(
            "background: transparent; color: #FFFFFF; "
            "border: 1px solid rgba(255,255,255,0.64); border-radius: 2px; "
            "font-family: 'Roboto Condensed'; font-style: italic; font-weight: 900; "
            "font-size: %1px; letter-spacing: 1px;")
            .arg(qMax(11, int(13 * fratio))));

        QPushButton *ctlExpBtn = new QPushButton(tr("CTL/EXP"), this);
        ctlExpBtn->setFixedSize(pillW, pillH);
        ctlExpBtn->setCursor(Qt::PointingHandCursor);
        ctlExpBtn->setStyleSheet(QString(
            "QPushButton { background: transparent; color: #FFFFFF; "
            "border: 1px solid rgba(255,255,255,0.64); border-radius: 2px; "
            "font-size: %1px; letter-spacing: 1px; padding: 0 6px; } "
            "QPushButton:hover { background: rgba(255,255,255,0.08); } "
            "QPushButton:checked { background: rgba(51,214,255,0.18); "
            "border: 1px solid #33D6FF; color: #33D6FF; }")
            .arg(qMax(11, int(12 * fratio))));
        ctlExpBtn->setCheckable(true);

        // customPanelButton::setValue updates visual state but does NOT emit
        // valueChanged, so routing through pedal_Button silently dropped the
        // signal that opens menuPage_pdl. Emit the floorBoard signal directly.
        QObject *board = this->parent();
        QObject::connect(ctlExpBtn, &QPushButton::toggled, this, [board, ctlExpBtn](bool on){
            if(board)
            {
                QMetaObject::invokeMethod(board, "pedal_buttonSignal",
                                          Qt::DirectConnection, Q_ARG(bool, on));
            }
            // Keep the hidden pedal_Button visual state in sync so other
            // listeners that read it stay coherent.
            Q_UNUSED(ctlExpBtn);
        });
        QObject::connect(this->pedal_Button, qOverload<bool>(&customPanelButton::valueChanged),
                         ctlExpBtn, &QPushButton::setChecked);

        // Right-aligned under "GUITAR MODE" — stretch before, modest margin after.
        headerLayout->addStretch(1);
        headerLayout->addWidget(gkIcon,    0, Qt::AlignVCenter);
        headerLayout->addSpacing(qRound(14 * ratio));
        headerLayout->addWidget(ctlExpBtn, 0, Qt::AlignVCenter);
        headerLayout->addSpacing(qRound(120 * ratio));
    }

    // Right-side toolbar duplicates the top header's nav — hide rather than delete
    // so existing signal/slot wiring continues to function.
    this->connectButton->hide();
    this->writeButton->hide();
    this->tuner_Button->hide();
    this->setup_Button->hide();
    this->system_Button->hide();
    this->pedal_Button->hide();
    this->assign1_Button->hide();

    // SY-1000 device label is redundant with the top-header wordmark.
    this->deviceHeader->hide();

    // Make the patch display main label use full height, vertically centered.
    {
        const QList<QLabel*> nameLabels = this->patchDisplay->findChildren<QLabel*>();
        for(QLabel *label : nameLabels)
        {
            QFont font = label->font();
            if(label->objectName() == "nameMain")
            {
                font.setPointSize(qMax(14, int(14 * fratio)));
                font.setBold(true);
                label->setFont(font);
                label->setAlignment(Qt::AlignLeft | Qt::AlignVCenter);
            }
            else
            {
                // Hide sub labels — not used in combined display
                label->hide();
            }
        }
    }
    if(QComboBox *quickLoadCombo = initPatch->findChild<QComboBox*>())
    {
        QFont comboFont = quickLoadCombo->font();
        comboFont.setPointSize(headerFontPointSize);
        quickLoadCombo->setFont(comboFont);
    }

    /*    this->temp1_copy_Button = new customButton(tr("Patch Copy"), false, QPoint(26*ratio, tempRowOffset), this, ":/images/pushbutton.png");
    this->temp1_copy_Button->setWhatsThis(tr("Copy current patch to clipboard<br>pressing this button will save the current patch to a clipboard<br>the clipboard is saved to file and is re-loaded<br>on the next session startup."));
    this->temp1_paste_Button = new customButton(tr("Patch Paste"), false, QPoint(112*ratio, tempRowOffset), this, ":/images/pushbutton.png");
    this->temp1_paste_Button->setWhatsThis(tr("Paste current patch from clipboard<br>pressing this button will load the current patch to a clipboard<br>the clipboard is re-loaded<br>from the previous session copy."));
    this->temp2_copy_Button = new customButton(tr("Patch Copy"), false, QPoint(222*ratio, tempRowOffset), this, ":/images/pushbutton.png");
    this->temp2_copy_Button->setWhatsThis(tr("Copy current patch to clipboard<br>pressing this button will save the current patch to a clipboard<br>the clipboard is saved to file and is re-loaded<br>on the next session startup."));
    this->temp2_paste_Button = new customButton(tr("Patch Paste"), false, QPoint(306*ratio, tempRowOffset), this, ":/images/pushbutton.png");
    this->temp2_paste_Button->setWhatsThis(tr("Paste current patch from clipboard<br>pressing this button will load the current patch to a clipboard<br>the clipboard is re-loaded<br>from the previous session copy."));
    this->temp3_copy_Button = new customButton(tr("Patch Copy"), false, QPoint(417*ratio, tempRowOffset), this, ":/images/pushbutton.png");
    this->temp3_copy_Button->setWhatsThis(tr("Copy current patch to clipboard<br>pressing this button will save the current patch to a clipboard<br>the clipboard is saved to file and is re-loaded<br>on the next session startup."));
    this->temp3_paste_Button = new customButton(tr("Patch Paste"), false, QPoint(501*ratio, tempRowOffset), this, ":/images/pushbutton.png");
    this->temp3_paste_Button->setWhatsThis(tr("Paste current patch from clipboard<br>pressing this button will load the current patch to a clipboard<br>the clipboard is re-loaded<br>from the previous session copy."));
    this->temp4_copy_Button = new customButton(tr("Patch Copy"), false, QPoint(612*ratio, tempRowOffset), this, ":/images/pushbutton.png");
    this->temp4_copy_Button->setWhatsThis(tr("Copy current patch to clipboard<br>pressing this button will save the current patch to a clipboard<br>the clipboard is saved to file and is re-loaded<br>on the next session startup."));
    this->temp4_paste_Button = new customButton(tr("Patch Paste"), false, QPoint(696*ratio, tempRowOffset), this, ":/images/pushbutton.png");
    this->temp4_paste_Button->setWhatsThis(tr("Paste current patch from clipboard<br>pressing this button will load the current patch to a clipboard<br>the clipboard is re-loaded<br>from the previous session copy."));
    this->temp5_copy_Button = new customButton(tr("Patch Copy"), false, QPoint(805*ratio, tempRowOffset), this, ":/images/pushbutton.png");
    this->temp5_copy_Button->setWhatsThis(tr("Copy current patch to clipboard<br>pressing this button will save the current patch to a clipboard<br>the clipboard is saved to file and is re-loaded<br>on the next session startup."));
    this->temp5_paste_Button = new customButton(tr("Patch Paste"), false, QPoint(889*ratio, tempRowOffset), this, ":/images/pushbutton.png");
    this->temp5_paste_Button->setWhatsThis(tr("Paste current patch from clipboard<br>pressing this button will load the current patch to a clipboard<br>the clipboard is re-loaded<br>from the previous session copy."));
*/
    SysxIO *sysxIO = &AppServices::instance().sysx();
    QObject::connect(this, &floorBoardDisplay::setStatusSymbol, sysxIO, &SysxIO::setStatusSymbol);
    QObject::connect(this, &floorBoardDisplay::setStatusProgress, sysxIO, &SysxIO::setStatusProgress);
    QObject::connect(this, &floorBoardDisplay::setStatusMessage, sysxIO, &SysxIO::setStatusMessage);

    QObject::connect(sysxIO, &SysxIO::notConnectedSignal, this, &floorBoardDisplay::notConnected);
    QObject::connect(this, &floorBoardDisplay::notConnectedSignal, this, &floorBoardDisplay::notConnected);

    QObject::connect(this->parent(), SIGNAL(updateSignal()), this, SLOT(updateDisplay()));
    QObject::connect(this, SIGNAL(updateSignal()), this->parent(), SIGNAL(updateSignal()));

    QObject::connect(this->connectButton, qOverload<bool>(&customButton::valueChanged), this, &floorBoardDisplay::connectSignal);
    QObject::connect(this->writeButton, qOverload<bool>(&customButton::valueChanged), this, &floorBoardDisplay::writeSignal);

    QObject::connect(this->assign1_Button, SIGNAL(valueChanged(bool)), this->parent(), SIGNAL(assign1_buttonSignal(bool)));
    QObject::connect(this->parent(), SIGNAL(assign1_statusSignal(bool)), this->assign1_Button, SLOT(setValue(bool)));
    QObject::connect(this->tuner_Button, SIGNAL(valueChanged(bool)), this->parent(), SIGNAL(tuner_buttonSignal(bool)));
    QObject::connect(this->setup_Button, SIGNAL(valueChanged(bool)), this->parent(), SIGNAL(setup_buttonSignal(bool)));
    QObject::connect(this->pedal_Button, SIGNAL(valueChanged(bool)), this->parent(), SIGNAL(pedal_buttonSignal(bool)));
    QObject::connect(this->system_Button, SIGNAL(valueChanged(bool)), this->parent(), SIGNAL(system_buttonSignal(bool)));
    // midi_Button removed — CC activity shows in bottom status bar instead

    //QObject::connect(this->parent(), SIGNAL(assign1_statusSignal(bool)), this->assign1_Button, SLOT(setValue(bool)));

    /* QObject::connect(this->temp1_copy_Button, SIGNAL(valueChanged(bool)),  this, SLOT(temp1_copy(bool)));
    QObject::connect(this->temp1_paste_Button, SIGNAL(valueChanged(bool)), this, SLOT(temp1_paste(bool)));
    QObject::connect(this->temp2_copy_Button, SIGNAL(valueChanged(bool)),  this, SLOT(temp2_copy(bool)));
    QObject::connect(this->temp2_paste_Button, SIGNAL(valueChanged(bool)), this, SLOT(temp2_paste(bool)));
    QObject::connect(this->temp3_copy_Button, SIGNAL(valueChanged(bool)),  this, SLOT(temp3_copy(bool)));
    QObject::connect(this->temp3_paste_Button, SIGNAL(valueChanged(bool)), this, SLOT(temp3_paste(bool)));
    QObject::connect(this->temp4_copy_Button, SIGNAL(valueChanged(bool)),  this, SLOT(temp4_copy(bool)));
    QObject::connect(this->temp4_paste_Button, SIGNAL(valueChanged(bool)), this, SLOT(temp4_paste(bool)));
    QObject::connect(this->temp5_copy_Button, SIGNAL(valueChanged(bool)),  this, SLOT(temp5_copy(bool)));
    QObject::connect(this->temp5_paste_Button, SIGNAL(valueChanged(bool)), this, SLOT(temp5_paste(bool)));

*/
    QObject::connect(this, SIGNAL(updateNameSignal(QString,int,int)), this->parent(), SIGNAL(updateNameSignal(QString,int,int)));
    //   set_temp();
    if(preferences->getPreferences("Midi", "DBug", "bool")=="true") sysxIO->deBug(QString("Auto connect initiate"));

    autoconnect();
}

floorBoardDisplay::~floorBoardDisplay()
{

}

QPoint floorBoardDisplay::getPos()
{
    return this->pos;
}

void floorBoardDisplay::setPos(QPoint newPos)
{
    this->move(newPos);
    this->pos = newPos;

    // Pull width from the top-level window so we get the final geometry, not the
    // partially-built parent's width at first call. Stretch in headerLayout
    // then pushes GK / CTL-EXP to the right edge.
    QWidget *top = this->window();
    const int refW = (top ? top->width() : this->parentWidget() ? this->parentWidget()->width() : 0);
    const int availableWidth = refW - newPos.x();
    if(availableWidth > 0)
    {
        this->setFixedWidth(availableWidth);
    }
}

void floorBoardDisplay::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);

    // Keep the rename overlay aligned with the patch display.
    if(this->nameEdit && this->patchDisplay)
    {
        this->nameEdit->setGeometry(static_cast<QWidget*>(this->patchDisplay)->geometry());
    }
}

void floorBoardDisplay::setValueDisplay(QString fxName, QString valueName, QString value)
{
    this->valueDisplay->setMainText(fxName);
    this->valueDisplay->setSubText(valueName, value);
}

void floorBoardDisplay::updateCombinedPatchDisplay()
{
    // Two-tone like Boss Tone Studio: cyan "[U45-3]" + white "BIG BALLAD".
    const QString tag  = this->currentBankPatchStr.isEmpty() ? QStringLiteral("[P01-1]")
                                                             : this->currentBankPatchStr;
    const QString name = this->patchName.isEmpty() ? tr("INIT PATCH")
                                                   : this->patchName;
    if(this->bankPatchTag)
    {
        this->bankPatchTag->setText(tag);
        this->bankPatchTag->adjustSize();
    }
    if(this->patchNameTag)
    {
        this->patchNameTag->setText(name);
        this->patchNameTag->adjustSize();
    }
}

void floorBoardDisplay::setPatchDisplay(QString patchName)
{
    SysxIO *sysxIO = &AppServices::instance().sysx();
    // Always update the name when called from updateDisplay() (device or file load).
    // The old filename guard blocked name updates when the device sent patch data
    // while the in-memory filename was still ":/default_guitar.syx", causing the
    // number to show but the name to stay blank.
    if(!patchName.isEmpty())
    {
        this->patchName = patchName;
        updateCombinedPatchDisplay();
    };
    if(sysxIO->getFileName() == tr("init patch") || sysxIO->getFileName() == ":/default_guitar.syx" || sysxIO->getFileName() == ":/default_bass.syx")
    {
        sysxIO->setFileName("");
        this->patchName = tr("INIT PATCH");
    }
    else
    {
        if(sysxIO->getFileName() == deviceType + tr(" patch"))
        {
            sysxIO->setFileName("");
            if(this->patchLoadError)
            {
                QMessageBox *msgBox = new QMessageBox();
                msgBox->setWindowTitle(deviceType + tr(" FloorBoard"));
                msgBox->setIcon(QMessageBox::Warning);
                msgBox->setTextFormat(Qt::RichText);
                QString msgText;
                msgText.append("<font size='+1'><b>");
                msgText.append(tr("Error while changing banks."));
                msgText.append("<b></font><br>");
                msgText.append(tr("An incorrect patch has been loaded. Please try to load the patch again."));
                msgBox->setText(msgText);
                msgBox->show();
                QTimer::singleShot(3000, msgBox, SLOT(deleteLater()));

                sysxIO->setBank(0);
                sysxIO->setPatch(0);
            };
        };
        //this->initPatch->setIndex(0);
    };
}

void floorBoardDisplay::setPatchNumDisplay(int bank, int patch)
{
    if(bank > 0)
    {
        if(bank <= bankTotalUser)
        {
            this->bankTypeLabel->setText(tr("USER"));
            this->bankTypeLabel->setStyleSheet("background: transparent; color: #33D6FF;");
        }
        else
        {
            this->bankTypeLabel->setText(tr("PRESET"));
            this->bankTypeLabel->setStyleSheet("background: transparent; color: #AAAAAA;");
        };

        QString str;
        str.append("[");
        if(bank < 51)
        {
            str.append("U");
            if(bank < 10) { str.append("0"); };
            str.append(QString::number(bank, 10));
        }
        else
        {
            str.append("P");
            if(bank < 60) { str.append("0"); };
            str.append(QString::number(bank-50, 10));
        };
        str.append("-");
        str.append(QString::number(patch, 10));
        str.append("]");
        this->currentBankPatchStr = str;
    }
    else
    {
        this->bankTypeLabel->setText(tr("TEMP"));
        this->bankTypeLabel->setStyleSheet("background: transparent; color: #FFCC00;");
        this->currentBankPatchStr = "";
    };
    updateCombinedPatchDisplay();
}

void floorBoardDisplay::updateDisplay()
{
    SysxIO *sysxIO = &AppServices::instance().sysx();
    Preferences *preferences = &AppServices::instance().preferences();
    QString hex1 = "00";
    if(preferences->getPreferences("Window", "BassMode", "bool")=="true"){hex1 = "02";};
    QList<QString> nameArray = sysxIO->getFileSource("10", hex1, "00", "00");
    QString name;
    for(int i=sysxNameOffset;i<(sysxNameOffset+nameLength);i++ )
    {

        QString hexStr = nameArray.at(i);
        bool ok;
        name.append( char(hexStr.toInt(&ok, 16)) );
    };

    QString patchName = name.trimmed();
    sysxIO->setCurrentPatchName(patchName);
    if(sysxIO->getRequestName() != patchName)
    {
        this->patchLoadError = true;
    }
    else
    {
        this->patchLoadError = false;
    };


    this->setPatchDisplay(patchName);

    // Always show bank/patch number when a patch is loaded, even offline.
    int bank = sysxIO->getBank();
    int patch = sysxIO->getPatch();
    if(bank != 0)
    {
        this->setPatchNumDisplay(bank, patch);
    }
    else
    {
        this->bankTypeLabel->setText("");
        this->currentBankPatchStr = "";
    };

    if(sysxIO->isDevice())
    {
        this->writeButton->setBlink(false);
        this->writeButton->setValue(true);
    }
    else
    {
        this->writeButton->setBlink(false);
        this->writeButton->setValue(false);
    };
}

void floorBoardDisplay::closeMenuPages()
{
    if(this->tuner_Button)   this->tuner_Button->setValue(false);
    if(this->setup_Button)   this->setup_Button->setValue(false);
    if(this->system_Button)  this->system_Button->setValue(false);
    if(this->pedal_Button)   this->pedal_Button->setValue(false);
    if(this->assign1_Button) this->assign1_Button->setValue(false);
}

void floorBoardDisplay::autoconnect()
{
    SysxIO *sysxIO = &AppServices::instance().sysx();
    if(sysxIO->deviceReady())
    {
        emit setStatusSymbol(2);
        emit setStatusMessage(tr("Connecting"));

        this->connectButton->setBlink(true);
        sysxIO->setDeviceReady(false); // Reserve the device for interaction.

        QObject::disconnect(sysxIO, SIGNAL(sysxReply(QString)));
        QObject::connect(sysxIO, SIGNAL(sysxReply(QString)), this, SLOT(autoConnectionResult(QString)));

        sysxIO->sysxOutput(idRequestString, 15);
    }
    else
    {
        notConnected();
        sysxIO->setNoError(true);		// Reset the error status (else we could never retry :) ).
    };
}

void floorBoardDisplay::autoConnectionResult(QString sysxMsg)
{
    Preferences *preferences = &AppServices::instance().preferences(); // Load the preferences.
    SysxIO *sysxIO = &AppServices::instance().sysx();
    QObject::disconnect(sysxIO, SIGNAL(sysxReply(QString)),
                        this, SLOT(autoConnectionResult(QString)));

    sysxIO->setDeviceReady(true); // Free the device after finishing interaction.
    const bool identityOk = hasSy1000IdentityReply(sysxMsg);
    if(identityOk)
    {
        if(preferences->getPreferences("Midi", "DBug", "bool")=="true")
        {
            sysxIO->deBug(QString("Auto connect succeeded, identity reply bytes=" + QString::number(sysxMsg.size()/2, 10)));
        };
        this->connectButton->setBlink(false);
        this->connectButton->setValue(true);
        sysxIO->setConnected(true);
        emit connectedSignal();
    }
    else
    {
        qWarning("CONNECT_AUTO_FAIL no valid identity reply bytes=%d", int(sysxMsg.size()/2));
        this->connectButton->setBlink(false);
        this->connectButton->setValue(false);
        sysxIO->setConnected(false);
        emit notConnectedSignal();
    };
}

/*void floorBoardDisplay::set_temp()
{   
      SysxIO *sysxIO = &AppServices::instance().sysx();
    QByteArray data;

    QFile file1("temp-1.syx");   // Read the sysx file .
    if (file1.open(QIODevice::ReadOnly))
    {	data = file1.readAll(); };

    QString sysxBuffer;
    for(int i=0;i<data.size();i++)
    {
        uchar byte = uchar(data[i]);
        int n = int(byte);
        QString hex = QString::number(n, 16).toUpper();     // convert QByteArray to QString
        if (hex.length() < 2) hex.prepend("0");
        sysxBuffer.append(hex);
    };
    if( data.size() == fullPatchSize)
    {
        QString patchText;
        uchar r;
        int a = sysxNameOffset; // locate patch text start position from the start of the file
        for (int b=0;b<nameLength;b++)
        {
            r = uchar(data[a+b]);
            patchText.append(r);         // extract the text characters from the current patch name.
        };
        this->temp1Display->setMainText(patchText, Qt::AlignCenter);
        sysxIO->temp1_sysxMsg = sysxBuffer;
    };

    data.clear();
    QFile file2("temp-2.syx");   // Read the sysx file .
    if (file2.open(QIODevice::ReadOnly))
    {	data = file2.readAll(); };

    sysxBuffer.clear();
    for(int i=0;i<data.size();i++)
    {
        uchar byte = uchar(data[i]);
        uint n = uint(byte);
        QString hex = QString::number(n, 16).toUpper();     // convert QByteArray to QString
        if (hex.length() < 2) hex.prepend("0");
        sysxBuffer.append(hex);
    };
    if( data.size() == fullPatchSize)
    {
        QString patchText;
        uchar r;
        int a = sysxNameOffset; // locate patch text start position from the start of the file
        for (int b=0;b<nameLength;b++)
        {
            r = uchar(data[a+b]);
            patchText.append(r);         // extract the text characters from the current patch name.
        };
        this->temp2Display->setMainText(patchText, Qt::AlignCenter);
        sysxIO->temp2_sysxMsg = sysxBuffer;
    };

    data.clear();
    QFile file3("temp-3.syx");   // Read the default GT-3 sysx file so we don't start empty handed.
    if (file3.open(QIODevice::ReadOnly))
    {	data = file3.readAll(); };


    sysxBuffer.clear();
    for(int i=0;i<data.size();i++)
    {
        uchar byte = uchar(data[i]);
        int n = int(byte);
        QString hex = QString::number(n, 16).toUpper();     // convert QByteArray to QString
        if (hex.length() < 2) hex.prepend("0");
        sysxBuffer.append(hex);
    };
    if( data.size() == fullPatchSize)
    {
        QString patchText;
        uchar r;
        int a = sysxNameOffset; // locate patch text start position from the start of the file
        for (int b=0;b<nameLength;b++)
        {
            r = uchar(data[a+b]);
            patchText.append(r);         // extract the text characters from the current patch name.
        };
        this->temp3Display->setMainText(patchText, Qt::AlignCenter);
        sysxIO->temp3_sysxMsg = sysxBuffer;
    };

    data.clear();
    QFile file4("temp-4.syx");   // Read the sysx file .
    if (file4.open(QIODevice::ReadOnly))
    {	data = file4.readAll(); };

    sysxBuffer.clear();
    for(int i=0;i<data.size();i++)
    {
        uchar byte = uchar(data[i]);
        int n = int(byte);
        QString hex = QString::number(n, 16).toUpper();     // convert QByteArray to QString
        if (hex.length() < 2) hex.prepend("0");
        sysxBuffer.append(hex);
    };
    if( data.size() == fullPatchSize)

    {
        QString patchText;
        uchar r;
        int a = sysxNameOffset; // locate patch text start position from the start of the file
        for (int b=0;b<nameLength;b++)
        {
            r = uchar(data[a+b]);
            patchText.append(r);         // extract the text characters from the current patch name.
        };
        this->temp4Display->setMainText(patchText, Qt::AlignCenter);
        sysxIO->temp4_sysxMsg = sysxBuffer;
    };

    data.clear();
    QFile file5("temp-5.syx");   // Read the sysx file .
    if (file5.open(QIODevice::ReadOnly))
    {	data = file5.readAll(); };

    sysxBuffer.clear();
    for(int i=0;i<data.size();i++)
    {
        uchar byte = uchar (data[i]);
        uint n = uint(byte);
        QString hex = QString::number(n, 16).toUpper();     // convert QByteArray to QString
        if (hex.length() < 2) hex.prepend("0");
        sysxBuffer.append(hex);
    };
    if( data.size() == fullPatchSize)

    {
        QString patchText;
        uchar r;
        int a = sysxNameOffset; // locate patch text start position from the start of the file
        for (int b=0;b<nameLength;b++)
        {
            r = uchar(data[a+b]);
            patchText.append(r);         // extract the text characters from the current patch name.
        };
        this->temp5Display->setMainText(patchText, Qt::AlignCenter);
        sysxIO->temp5_sysxMsg = sysxBuffer;
    };
}*/

/*void floorBoardDisplay::temp1_copy(bool value)
{
    Q_UNUSED(value);
    SysxIO *sysxIO = &AppServices::instance().sysx();

    QString sysxMsg;
    QList< QList<QString> > patchData = sysxIO->getFileSource().hex; // Get the loaded patch data.
    QString addr1 = tempBulkWrite;  // temp address
    QString addr2 = QString::number(0, 16).toUpper();

    for(int i=0;i<patchData.size();++i)
    {
        QList<QString> data = patchData.at(i);
        for(int x=0;x<data.size();++x)
        {
            QString hex;
            if(x == sysxAddressOffset)
            { hex = addr1; }
            else if(x == sysxAddressOffset + 1)
            {	hex = addr2; }
            else
            {	hex = data.at(x);	};
            if (hex.length() < 2) hex.prepend("0");
            sysxMsg.append(hex);
        };
    };
    if( sysxMsg.size()/2 == fullPatchSize)
    {
        this->patchName = sysxIO->getCurrentPatchName();
        this->temp1Display->setMainText(patchName, Qt::AlignCenter);
        sysxIO->temp1_sysxMsg = sysxMsg;
        save_temp("temp-1.syx", sysxMsg);
    } else {
        QApplication::beep();
        QString size = QString::number(sysxMsg.size()/2, 10);
        sysxIO->emitStatusdBugMessage(tr("in-consistant patch data detected ") + size + tr("bytes: re-save or re-load file to correct"));
    };
}

void floorBoardDisplay::temp1_paste(bool value)
{
    Q_UNUSED(value);
    SysxIO *sysxIO = &AppServices::instance().sysx();
    this->temp1_sysxMsg = sysxIO->temp1_sysxMsg;
    if (!temp1_sysxMsg.isEmpty() && sysxIO->deviceReady() )
    {
        SysxIO *sysxIO = &AppServices::instance().sysx();
        sysxIO->setFileSource("patch", temp1_sysxMsg);
        emit updateSignal();
        if(sysxIO->isConnected()) { sysxIO->writeToBuffer(); };
    }
    else
    {
        QApplication::beep();
        sysxIO->emitStatusdBugMessage(tr("patch must be copied to clipboard first"));
    };
}

void floorBoardDisplay::temp2_copy(bool value)
{
    Q_UNUSED(value);
    SysxIO *sysxIO = &AppServices::instance().sysx();

    QString sysxMsg;
    QList< QList<QString> > patchData = sysxIO->getFileSource().hex; // Get the loaded patch data.
    QString addr1 = tempBulkWrite;  // temp address
    QString addr2 = QString::number(0, 16).toUpper();

    for(int i=0;i<patchData.size();++i)
    {
        QList<QString> data = patchData.at(i);
        for(int x=0;x<data.size();++x)
        {
            QString hex;
            if(x == sysxAddressOffset)
            { hex = addr1; }
            else if(x == sysxAddressOffset + 1)
            {	hex = addr2; }
            else
            {	hex = data.at(x);	};
            if (hex.length() < 2) hex.prepend("0");
            sysxMsg.append(hex);
        };
    };
    if( sysxMsg.size()/2 == fullPatchSize)
    {
        this->patchName = sysxIO->getCurrentPatchName();
        this->temp2Display->setMainText(patchName, Qt::AlignCenter);
        sysxIO->temp2_sysxMsg = sysxMsg;
        save_temp("temp-2.syx", sysxMsg);
    } else {
        QApplication::beep();
        QString size = QString::number(sysxMsg.size()/2, 10);
        sysxIO->emitStatusdBugMessage(tr("in-consistant patch data detected ") + size + tr("bytes: re-save or re-load file to correct"));
    };
}

void floorBoardDisplay::temp2_paste(bool value)
{
    Q_UNUSED(value);
    SysxIO *sysxIO = &AppServices::instance().sysx();
    this->temp2_sysxMsg = sysxIO->temp2_sysxMsg;
    if (!temp2_sysxMsg.isEmpty() && sysxIO->deviceReady() )
    {
        SysxIO *sysxIO = &AppServices::instance().sysx();
        sysxIO->setFileSource("patch", temp2_sysxMsg);
        emit updateSignal();
        if(sysxIO->isConnected()) { sysxIO->writeToBuffer(); };
    }else
    {
        QApplication::beep();
        sysxIO->emitStatusdBugMessage(tr("patch must be copied to clipboard first"));
    };
}

void floorBoardDisplay::temp3_copy(bool value)
{
    Q_UNUSED(value);
    SysxIO *sysxIO = &AppServices::instance().sysx();

    QString sysxMsg;
    QList< QList<QString> > patchData = sysxIO->getFileSource().hex; // Get the loaded patch data.
    QString addr1 = tempBulkWrite;  // temp address
    QString addr2 = QString::number(0, 16).toUpper();

    for(int i=0;i<patchData.size();++i)
    {
        QList<QString> data = patchData.at(i);
        for(int x=0;x<data.size();++x)
        {
            QString hex;
            if(x == sysxAddressOffset)
            { hex = addr1; }
            else if(x == sysxAddressOffset + 1)
            {	hex = addr2; }
            else
            {	hex = data.at(x);	};
            if (hex.length() < 2) hex.prepend("0");
            sysxMsg.append(hex);
        };
    };
    if( sysxMsg.size()/2 == fullPatchSize)
    {
        this->patchName = sysxIO->getCurrentPatchName();
        this->temp3Display->setMainText(patchName, Qt::AlignCenter);
        sysxIO->temp3_sysxMsg = sysxMsg;
        save_temp("temp-3.syx", sysxMsg);
    } else {
        QApplication::beep();
        QString size = QString::number(sysxMsg.size()/2, 10);
        sysxIO->emitStatusdBugMessage(tr("in-consistant patch data detected ") + size + tr("bytes: re-save or re-load file to correct"));
    };
}

void floorBoardDisplay::temp3_paste(bool value)
{
    Q_UNUSED(value);
    SysxIO *sysxIO = &AppServices::instance().sysx();
    this->temp3_sysxMsg = sysxIO->temp3_sysxMsg;
    if (!temp3_sysxMsg.isEmpty() && sysxIO->deviceReady() )
    {
        SysxIO *sysxIO = &AppServices::instance().sysx();
        sysxIO->setFileSource("patch", temp3_sysxMsg);
        emit updateSignal();
        if(sysxIO->isConnected()) { sysxIO->writeToBuffer(); };
    }else
    {
        QApplication::beep();
        sysxIO->emitStatusdBugMessage(tr("patch must be copied to clipboard first"));
    };
}

void floorBoardDisplay::temp4_copy(bool value)
{
    Q_UNUSED(value);
    SysxIO *sysxIO = &AppServices::instance().sysx();

    QString sysxMsg;
    QList< QList<QString> > patchData = sysxIO->getFileSource().hex; // Get the loaded patch data.
    QString addr1 = tempBulkWrite;  // temp address
    QString addr2 = QString::number(0, 16).toUpper();

    for(int i=0;i<patchData.size();++i)
    {
        QList<QString> data = patchData.at(i);
        for(int x=0;x<data.size();++x)
        {
            QString hex;
            if(x == sysxAddressOffset)
            { hex = addr1; }
            else if(x == sysxAddressOffset + 1)
            {	hex = addr2; }
            else
            {	hex = data.at(x);	};
            if (hex.length() < 2) hex.prepend("0");
            sysxMsg.append(hex);
        };
    };
    if( sysxMsg.size()/2 == fullPatchSize)
    {
        this->patchName = sysxIO->getCurrentPatchName();
        this->temp4Display->setMainText(patchName, Qt::AlignCenter);
        sysxIO->temp4_sysxMsg = sysxMsg;
        save_temp("temp-4.syx", sysxMsg);
    } else {
        QApplication::beep();
        QString size = QString::number(sysxMsg.size()/2, 10);
        sysxIO->emitStatusdBugMessage(tr("in-consistant patch data detected ") + size + tr("bytes: re-save or re-load file to correct"));
    };
}

void floorBoardDisplay::temp4_paste(bool value)
{
    Q_UNUSED(value);
    SysxIO *sysxIO = &AppServices::instance().sysx();
    this->temp4_sysxMsg = sysxIO->temp4_sysxMsg;
    if (!temp4_sysxMsg.isEmpty() && sysxIO->deviceReady() )
    {
        SysxIO *sysxIO = &AppServices::instance().sysx();
        sysxIO->setFileSource("patch", temp4_sysxMsg);
        emit updateSignal();
        if(sysxIO->isConnected()) { sysxIO->writeToBuffer(); };
    }else
    {
        QApplication::beep();
        sysxIO->emitStatusdBugMessage(tr("patch must be copied to clipboard first"));
    };
}

void floorBoardDisplay::temp5_copy(bool value)
{
    Q_UNUSED(value);
    SysxIO *sysxIO = &AppServices::instance().sysx();

    QString sysxMsg;
    QList< QList<QString> > patchData = sysxIO->getFileSource().hex; // Get the loaded patch data.
    QString addr1 = tempBulkWrite;  // temp address
    QString addr2 = QString::number(0, 16).toUpper();

    for(int i=0;i<patchData.size();++i)
    {
        QList<QString> data = patchData.at(i);
        for(int x=0;x<data.size();++x)
        {
            QString hex;
            if(x == sysxAddressOffset)
            { hex = addr1; }
            else if(x == sysxAddressOffset + 1)
            {	hex = addr2; }
            else
            {	hex = data.at(x);	};
            if (hex.length() < 2) hex.prepend("0");
            sysxMsg.append(hex);
        };
    };
    if( sysxMsg.size()/2 == fullPatchSize)
    {
        this->patchName = sysxIO->getCurrentPatchName();
        this->temp5Display->setMainText(patchName, Qt::AlignCenter);
        sysxIO->temp5_sysxMsg = sysxMsg;
        save_temp("temp-5.syx", sysxMsg);
    } else {
        QApplication::beep();
        QString size = QString::number(sysxMsg.size()/2, 10);
        sysxIO->emitStatusdBugMessage(tr("in-consistant patch data detected ") + size + tr("bytes: re-save or re-load file to correct"));
    };
}

void floorBoardDisplay::temp5_paste(bool value)
{
    Q_UNUSED(value);
    SysxIO *sysxIO = &AppServices::instance().sysx();
    this->temp5_sysxMsg = sysxIO->temp5_sysxMsg;
    if (!temp5_sysxMsg.isEmpty() && sysxIO->deviceReady() )
    {
        SysxIO *sysxIO = &AppServices::instance().sysx();
        sysxIO->setFileSource("patch", temp5_sysxMsg);
        emit updateSignal();
        if(sysxIO->isConnected()) { sysxIO->writeToBuffer(); };
    }else
    {
        QApplication::beep();
        sysxIO->emitStatusdBugMessage(tr("patch must be copied to clipboard first"));
    };
}

void floorBoardDisplay::save_temp(QString fileName, QString sysxMsg)
{
    QFile file(fileName);
    if (file.open(QIODevice::WriteOnly))
    {
        QByteArray out;
        uint count=0;
        QString data = sysxMsg;
        int x = data.size()/2;
        for (int a=0;a<x;++a)
        {
            QString str = data.at(a*2);
            str.append(data.at((a*2)+1));
            bool ok;
            int n = str.toInt(&ok, 16);
            out[count] = char(n);
            count++;
        };
        file.write(out);
    };
}*/

void floorBoardDisplay::connectSignal(bool value)
{
    SysxIO *sysxIO = &AppServices::instance().sysx();
    this->connectButtonActive = value;
    if(connectButtonActive == true && sysxIO->deviceReady())
    {
        emit setStatusSymbol(2);
        emit setStatusMessage(tr("Connecting"));
        this->connectButton->setBlink(true);
        sysxIO->setDeviceReady(false); // Reserve the device for interaction.

        QObject::disconnect(sysxIO, SIGNAL(sysxReply(QString)));
        QObject::connect(sysxIO, SIGNAL(sysxReply(QString)),
                         this, SLOT(connectionResult(QString)));

        sysxIO->sysxOutput(idRequestString, 15); // SY-1000 Identity Request.
    }
    else
    {
        notConnected();
        sysxIO->setNoError(true);		// Reset the error status (else we could never retry :) ).
    };
}

void floorBoardDisplay::connectionResult(QString sysxMsg)
{
    SysxIO *sysxIO = &AppServices::instance().sysx();
    QObject::disconnect(sysxIO, SIGNAL(sysxReply(QString)),
                        this, SLOT(connectionResult(QString)));

    sysxIO->setDeviceReady(true); // Free the device after finishing interaction.

    //DeBugGING OUTPUT
    Preferences *preferences = &AppServices::instance().preferences(); // Load the preferences.
    const bool identityOk = hasSy1000IdentityReply(sysxMsg);
    if(sysxIO->noError())
    {
        if(identityOk && connectButtonActive == true)
        {
            this->connectButton->setBlink(false);
            this->connectButton->setValue(true);
            sysxIO->setConnected(true);
            emit connectedSignal();
            qWarning("CONNECT_OK identity reply bytes=%d", int(sysxMsg.size()/2));

            if(sysxIO->getBank() != 0)
            {
                this->writeButton->setBlink(false);
                this->writeButton->setValue(false);
            };
        }
        else if(!sysxMsg.isEmpty())
        {
            this->connectButton->setBlink(false);
            this->connectButton->setValue(false);            
            sysxIO->setMode("mode0");
            sysxIO->setConnected(false);
            qWarning("CONNECT_FAIL wrong device reply bytes=%d", int(sysxMsg.size()/2));
            AppServices::instance().midi().closePorts();

            QMessageBox *msgBox = new QMessageBox();
            msgBox->setWindowTitle(deviceType + tr(" FloorBoard connection Error !!"));
            msgBox->setIcon(QMessageBox::Warning);
            msgBox->setTextFormat(Qt::RichText);
            QString msgText;
            msgText.append("<font size='+1'><b>");
            msgText.append(tr("The device connected is not a Boss ") + deviceType + tr(" Guitar Synthesizer."));
            if (sysxMsg.contains(idRequestString))
            {msgText.append(tr("<br>Midi loopback detected, ensure midi device 'thru' is switched off.")); };
            msgText.append("<b></font>");
            msgBox->setText(msgText);
            msgBox->show();
            QTimer::singleShot(3000, msgBox, SLOT(deleteLater()));
            notConnected();

            emit setStatusSymbol(0);
            emit setStatusProgress(0);
            emit setStatusMessage(tr("Not connected"));
        }
        else
        {
            this->connectButton->setBlink(false);
            this->connectButton->setValue(false);
            sysxIO->setMode("mode2");
            sysxIO->setMode("mode0");
            sysxIO->setConnected(false);
            midiIO *probe = &AppServices::instance().midi();
            const int inPort = probe->getInDevice();
            const int outPort = probe->getOutDevice();
            qWarning("CONNECT_FAIL no identity reply. midiIn=%s midiOut=%s",
                     preferences->getPreferences("Midi", "MidiIn", "name").toUtf8().constData(),
                     preferences->getPreferences("Midi", "MidiOut", "name").toUtf8().constData());
            qWarning("CONNECT_FAIL resolved ports in=%d out=%d auto=%s",
                     inPort,
                     outPort,
                     preferences->getPreferences("Midi", "Device", "bool").toUtf8().constData());
            AppServices::instance().midi().closePorts();

            preferencesDialog *dialog = new preferencesDialog(false);
            dialog->topLevelWidget();
            if(dialog->exec())
            {
                Preferences *preferences = &AppServices::instance().preferences();
                QString dBug = (dialog->midiSettings->dBugCheckBox->checkState())?QString("true"):QString("false");
                QString auto_device = (dialog->midiSettings->autoCheckBox->checkState())?QString("true"):QString("false");
                QString midiInDeviceName = (dialog->midiSettings->midiInDeviceName);
                QString midiOutDeviceName = (dialog->midiSettings->midiOutDeviceName);
                QString midiTxChSet =QString::number(dialog->midiSettings->midiTxChSpinBox->value());
                preferences->setPreferences("Midi", "MidiIn", "name", midiInDeviceName);
                preferences->setPreferences("Midi", "MidiOut", "name", midiOutDeviceName);
                preferences->setPreferences("Midi", "DBug", "bool", dBug);
                preferences->setPreferences("Midi", "Device", "bool", auto_device);
                preferences->setPreferences("Midi", "TxCh", "set", midiTxChSet);
                preferences->savePreferences();   
                dialog->deleteLater();
            };
        };
    }
    else
    {
        notConnected();
        sysxIO->setNoError(true);		// Reset the error status (else we could never retry :) ).
    };
}

void floorBoardDisplay::writeSignal(bool)
{
    this->writeButton->setValue(true);
    this->writeButton->setBlink(true);
    SysxIO *sysxIO = &AppServices::instance().sysx();
    if(sysxIO->isConnected()/* && sysxIO->deviceReady()*/) /* Check if we are connected and if the device is free. */
    {
        writeDialog->listUpdate();
        writeDialog->isWindow();
        writeDialog->raise();
        writeDialog->show();
        this->writeButton->setBlink(false);
        this->writeButton->setValue(false);
    };

}

void floorBoardDisplay::writeToBuffer()
{
    SysxIO *sysxIO = &AppServices::instance().sysx();
    QMessageBox *msgBox = new QMessageBox();
    msgBox->setWindowTitle(deviceType + tr(" FloorBoard"));
    msgBox->setIcon(QMessageBox::Warning);
    msgBox->setTextFormat(Qt::RichText);
    QString msgText;
    msgText.append("<font size='+1'><b>");
    msgText.append(tr("You have not chosen a User Patch address to Write the patch to"));
    msgText.append("<b></font><br>");
    msgText.append(tr("This will only update the SY-1000 Temporary Buffer memory<br>"));
    msgText.append(tr (" with the editor patch. "));
    msgBox->setInformativeText(tr("Select the required destination patch <br>by a single-click on the left panel Patch-Tree"));
    msgBox->setText(msgText);
    msgBox->show();
    QTimer::singleShot(8000, msgBox, SLOT(deleteLater()));

    sysxIO->writeToBuffer();
    sysxIO->setSyncStatus(true);

    this->writeButton->setBlink(false);	// Sync so we stop blinking the button
    this->writeButton->setValue(false);	// and activate the write button.
}

void floorBoardDisplay::writeToMemory()
{

}

void floorBoardDisplay::patchChangeFailed()
{
    SysxIO *sysxIO = &AppServices::instance().sysx();
    sysxIO->setBank(sysxIO->getLoadedBank());
    sysxIO->setPatch(sysxIO->getLoadedPatch());
    setPatchNumDisplay(sysxIO->getLoadedBank(), sysxIO->getLoadedPatch());
}

void floorBoardDisplay::resetDevice(QString sysxMsg)
{
    Q_UNUSED(sysxMsg);
    SysxIO *sysxIO = &AppServices::instance().sysx();
    QObject::disconnect(sysxIO, SIGNAL(sysxReply(QString)), this, SLOT(resetDevice(QString)));

    if(sysxIO->getBank() != sysxIO->getLoadedBank() || sysxIO->getPatch() != sysxIO->getLoadedPatch())
    {
        sysxIO->setLoadedBank(sysxIO->getBank());
        sysxIO->setLoadedPatch(sysxIO->getPatch());
    };
    sysxIO->setDeviceReady(true);	// Free the device after finishing interaction.
    qApp->restoreOverrideCursor ();
}

void floorBoardDisplay::patchSelectSignal(int bank, int patch)
{
    SysxIO *sysxIO = &AppServices::instance().sysx();
    if(blinkCount == 0)
    {
        currentSyncStatus = sysxIO->getSyncStatus();
        sysxIO->setSyncStatus(false);
        writeButton->setBlink(false);
    };

    sysxIO->setBank(bank);
    sysxIO->setPatch(patch);

    if(blinkCount == 0)
    {
        QObject::connect(timer, SIGNAL(timeout()), this, SLOT(blinkSellectedPatch()));
        timer->start(sellectionBlinkInterval);
    }
    else
    {
        blinkCount = 0;
    };
}

void floorBoardDisplay::blinkSellectedPatch(bool active)
{
    SysxIO *sysxIO = &AppServices::instance().sysx();
    int bank = sysxIO->getBank();
    int patch = sysxIO->getPatch();

    if(active && blinkCount <= (sellectionBlinks * 2) - 1)
    {
        if(blinkCount % 2 == 0)
        {
            this->bankTypeLabel->setText("");
            this->currentBankPatchStr = "";
            updateCombinedPatchDisplay();
        }
        else
        {
            setPatchNumDisplay(bank, patch);
        };
        blinkCount++;
    }
    else
    {
        QObject::disconnect(timer, SIGNAL(timeout()), this, SLOT(blinkSellectedPatch()));
        timer->stop();
        blinkCount = 0;
        sysxIO->setSyncStatus(currentSyncStatus);
        if(currentSyncStatus || sysxIO->getLoadedBank() == 0)
        {
            writeButton->setBlink(false);
        };
        setPatchNumDisplay(bank,patch);
    };
}

void floorBoardDisplay::patchLoadSignal(int bank, int patch)
{
    blinkSellectedPatch(false);

    SysxIO *sysxIO = &AppServices::instance().sysx();
    sysxIO->setBank(bank);
    sysxIO->setPatch(patch);
}

void floorBoardDisplay::notConnected()
{
    this->connectButton->setBlink(false);
    this->connectButton->setValue(false);
    this->writeButton->setBlink(false);
    this->writeButton->setValue(false);

    SysxIO *sysxIO = &AppServices::instance().sysx();
    if(sysxIO->mode>2)
    {
        sysxIO->setMode("mode2");
    };
    if(sysxIO->mode>0)
    {
        sysxIO->setMode("mode0");
    };
    sysxIO->patch_loaded = false;
    sysxIO->setConnected(false);
    sysxIO->setSyncStatus(false);
    sysxIO->setDeviceReady(true);	// Free the device after finishing interaction.

    emit setStatusSymbol(0);
    emit setStatusProgress(0);
    emit setStatusMessage(tr("Not connected"));
}

void floorBoardDisplay::valueChanged(bool value, QString hex1, QString hex2, QString hex3)
{
    Q_UNUSED(value);
    Q_UNUSED(hex1);
    Q_UNUSED(hex2);
    Q_UNUSED(hex3);
}


