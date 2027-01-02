// SPDX-License-Identifier: GPL-3.0-or-later
#include "snow_shot/fastwindow/override_badge.h"

#include <QDialog>
#include <QDir>
#include <QEvent>
#include <QFontMetrics>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QMainWindow>
#include <QPalette>
#include <QPushButton>
#include <QScrollArea>
#include <QStringList>
#include <QVBoxLayout>
#include <QWidget>

#include <algorithm>
#include <utility>

namespace snow_shot::fastwindow {
namespace {

constexpr int kBadgeMarginPx = 12;
constexpr int kBadgeHeightPx = 28;
constexpr int kBadgeMaxWidthPx = 240;
constexpr int kBadgeHorizontalPadPx = 24;
constexpr int kDialogWidthPx = 460;
constexpr int kDialogHeightPx = 420;
constexpr int kDialogMaxWidthPx = 480;
constexpr int kDialogMaxHeightPx = 520;

QString buildBadgeLabel(const LaunchConfig& config) {
    if (!config.instance.isEmpty()) {
        return QStringLiteral("隔离实例: ") + config.instance;
    }
    return QStringLiteral("自定义数据目录");
}

QString buildBadgeTooltip(const LaunchConfig& config) {
    QStringList lines;
    lines.push_back(QStringLiteral("当前生效的非默认启动覆写（点击查看详情）"));
    for (const OverrideEntry& entry : config.activeOverrides) {
        lines.push_back(QStringLiteral("• %1 [%2]: %3")
                            .arg(entry.label, overrideSourceLabel(entry.source), entry.value));
    }
    return lines.join(u'\n');
}

QWidget* buildInfoCard(const QString& title, const QString& sourceTag, const QString& value,
                       bool dark, QWidget* parent) {
    auto* card = new QWidget(parent);
    const QString cardBg = dark ? QStringLiteral("#262626") : QStringLiteral("#F7F7F8");
    const QString titleColor = dark ? QStringLiteral("#D9D9D9") : QStringLiteral("#595959");
    const QString valueColor = dark ? QStringLiteral("#F5F5F5") : QStringLiteral("#1F1F1F");
    const QString tagBg = dark ? QStringLiteral("#3E2D14") : QStringLiteral("#FFF0D6");
    const QString tagFg = dark ? QStringLiteral("#FFD89B") : QStringLiteral("#6B4200");

    card->setStyleSheet(
        QStringLiteral("QWidget { background: %1; border-radius: 10px; }").arg(cardBg));

    auto* layout = new QVBoxLayout(card);
    layout->setContentsMargins(14, 12, 14, 12);
    layout->setSpacing(6);

    auto* headerRow = new QHBoxLayout();
    headerRow->setContentsMargins(0, 0, 0, 0);
    headerRow->setSpacing(8);

    auto* titleLabel = new QLabel(title, card);
    titleLabel->setStyleSheet(
        QStringLiteral("QLabel { color: %1; font-size: 12px; font-weight: 600; background: transparent; }")
            .arg(titleColor));
    headerRow->addWidget(titleLabel);
    headerRow->addStretch(1);

    if (!sourceTag.isEmpty()) {
        auto* sourceLabel = new QLabel(sourceTag, card);
        sourceLabel->setStyleSheet(
            QStringLiteral("QLabel { color: %1; background: %2; border-radius: 8px; "
                           "padding: 2px 8px; font-size: 11px; font-weight: 600; }")
                .arg(tagFg, tagBg));
        headerRow->addWidget(sourceLabel);
    }
    layout->addLayout(headerRow);

    auto* valueLabel = new QLabel(value, card);
    valueLabel->setWordWrap(true);
    valueLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    valueLabel->setStyleSheet(
        QStringLiteral("QLabel { color: %1; font-size: 13px; background: transparent; }")
            .arg(valueColor));
    layout->addWidget(valueLabel);

    return card;
}

} // namespace

OverrideBadgeController* OverrideBadgeController::attachIfNeeded(QMainWindow* window,
                                                                 const LaunchConfig& config) {
    if (window == nullptr || !config.hasOverrides()) {
        return nullptr;
    }
    return new OverrideBadgeController(window, config);
}

OverrideBadgeController::OverrideBadgeController(QMainWindow* window, LaunchConfig config)
    : QObject(window), m_window(window), m_config(std::move(config)) {
    auto* badge = new QPushButton(window);
    badge->setObjectName(QStringLiteral("snowFastWindowOverrideBadge"));
    badge->setCursor(Qt::PointingHandCursor);
    badge->setFocusPolicy(Qt::NoFocus);
    badge->setFixedHeight(kBadgeHeightPx);
    badge->setMaximumWidth(kBadgeMaxWidthPx);
    badge->setToolTip(buildBadgeTooltip(m_config));
    connect(badge, &QPushButton::clicked, this, &OverrideBadgeController::openDetailsDialog);
    m_badge = badge;

    m_window->installEventFilter(this);
    applyThemeStyling();
    repositionBadge();
    m_badge->show();
    m_badge->raise();
}

OverrideBadgeController::~OverrideBadgeController() {
    if (m_window) {
        m_window->removeEventFilter(this);
    }
}

bool OverrideBadgeController::eventFilter(QObject* watched, QEvent* event) {
    if (watched != m_window || event == nullptr) {
        return false;
    }
    switch (event->type()) {
    case QEvent::Resize:
    case QEvent::Show:
        repositionBadge();
        if (m_badge) {
            m_badge->raise();
        }
        break;
    case QEvent::PaletteChange:
    case QEvent::ApplicationPaletteChange:
        applyThemeStyling();
        break;
    default:
        break;
    }
    return false;
}

bool OverrideBadgeController::isDarkWindowTheme() const {
    if (!m_window) {
        return false;
    }
    return m_window->palette().color(QPalette::Window).lightness() < 128;
}

void OverrideBadgeController::applyThemeStyling() {
    if (!m_badge) {
        return;
    }
    const bool dark = isDarkWindowTheme();
    const QString bg = dark ? QStringLiteral("#3E2D14") : QStringLiteral("#FFF0D6");
    const QString fg = dark ? QStringLiteral("#FFD89B") : QStringLiteral("#6B4200");
    const QString border = dark ? QStringLiteral("#7A5922") : QStringLiteral("#E0B266");

    m_badge->setStyleSheet(
        QStringLiteral("QPushButton#snowFastWindowOverrideBadge {"
                       " background-color: %1;"
                       " color: %2;"
                       " border: 1px solid %3;"
                       " border-radius: 14px;"
                       " padding: 0 12px;"
                       " font-size: 12px;"
                       " font-weight: 600;"
                       "}"
                       "QPushButton#snowFastWindowOverrideBadge:hover {"
                       " border-width: 1px;"
                       "}")
            .arg(bg, fg, border));

    const QString fullText = buildBadgeLabel(m_config);
    const QFontMetrics metrics(m_badge->font());
    const int textLimit = kBadgeMaxWidthPx - kBadgeHorizontalPadPx;
    m_badge->setText(metrics.elidedText(fullText, Qt::ElideRight, textLimit));
    const int desiredWidth =
        std::min(kBadgeMaxWidthPx, metrics.horizontalAdvance(m_badge->text()) + kBadgeHorizontalPadPx + 4);
    m_badge->setFixedWidth(desiredWidth);
    repositionBadge();
}

void OverrideBadgeController::repositionBadge() {
    if (!m_window || !m_badge) {
        return;
    }
    const int x = std::max(kBadgeMarginPx, m_window->width() - m_badge->width() - kBadgeMarginPx);
    const int y = std::max(kBadgeMarginPx, m_window->height() - m_badge->height() - kBadgeMarginPx);
    m_badge->move(x, y);
}

void OverrideBadgeController::openDetailsDialog() {
    if (!m_window) {
        return;
    }
    const bool dark = isDarkWindowTheme();
    const QString surfaceBg = dark ? QStringLiteral("#1A1A1A") : QStringLiteral("#FFFFFF");
    const QString textColor = dark ? QStringLiteral("#F5F5F5") : QStringLiteral("#1F1F1F");
    const QString closeBg = dark ? QStringLiteral("#2D2D2D") : QStringLiteral("#F0F0F0");
    const QString closeHoverBg = dark ? QStringLiteral("#3B3B3B") : QStringLiteral("#E2E2E2");

    QDialog dialog(m_window);
    dialog.setModal(true);
    dialog.setWindowTitle(QStringLiteral("当前生效的非默认启动覆写"));
    dialog.setWindowFlags(Qt::Dialog | Qt::FramelessWindowHint);
    dialog.setMaximumSize(kDialogMaxWidthPx, kDialogMaxHeightPx);
    dialog.setFixedSize(kDialogWidthPx, kDialogHeightPx);
    dialog.setStyleSheet(
        QStringLiteral("QDialog { background: %1; border-radius: 12px; }").arg(surfaceBg));

    auto* rootLayout = new QVBoxLayout(&dialog);
    rootLayout->setContentsMargins(20, 16, 20, 20);
    rootLayout->setSpacing(12);

    // Top bar only (title + close button); no bottom action bar per modal layout standard.
    auto* topBar = new QHBoxLayout();
    topBar->setContentsMargins(0, 0, 0, 0);
    topBar->setSpacing(8);

    auto* heading = new QLabel(QStringLiteral("当前生效的非默认启动覆写"), &dialog);
    heading->setStyleSheet(
        QStringLiteral("QLabel { color: %1; font-size: 15px; font-weight: 700; }").arg(textColor));
    topBar->addWidget(heading);
    topBar->addStretch(1);

    auto* closeButton = new QPushButton(QStringLiteral("关闭"), &dialog);
    closeButton->setCursor(Qt::PointingHandCursor);
    closeButton->setStyleSheet(
        QStringLiteral("QPushButton { background: %1; color: %2; border: none; border-radius: 8px; "
                       "padding: 5px 12px; font-size: 12px; font-weight: 600; }"
                       "QPushButton:hover { background: %3; }")
            .arg(closeBg, textColor, closeHoverBg));
    connect(closeButton, &QPushButton::clicked, &dialog, &QDialog::accept);
    topBar->addWidget(closeButton);
    rootLayout->addLayout(topBar);

    auto* scrollArea = new QScrollArea(&dialog);
    scrollArea->setWidgetResizable(true);
    scrollArea->setFrameShape(QFrame::NoFrame);
    scrollArea->setStyleSheet(
        QStringLiteral("QScrollArea { background: transparent; border: none; }"));

    auto* contentWidget = new QWidget(scrollArea);
    contentWidget->setStyleSheet(QStringLiteral("QWidget { background: transparent; }"));
    auto* contentLayout = new QVBoxLayout(contentWidget);
    contentLayout->setContentsMargins(0, 0, 4, 0);
    contentLayout->setSpacing(10);

    for (const OverrideEntry& entry : m_config.activeOverrides) {
        contentLayout->addWidget(buildInfoCard(
            entry.label, overrideSourceLabel(entry.source), entry.value, dark, contentWidget));
    }

    contentLayout->addWidget(
        buildInfoCard(QStringLiteral("当前生效用户数据目录"), QString(),
                      QDir::toNativeSeparators(m_config.userDataDir), dark, contentWidget));
    contentLayout->addWidget(
        buildInfoCard(QStringLiteral("默认便携用户数据目录"), QString(),
                      QDir::toNativeSeparators(m_config.defaultUserDataDir), dark, contentWidget));
    contentLayout->addStretch(1);

    scrollArea->setWidget(contentWidget);
    rootLayout->addWidget(scrollArea, 1);

    dialog.exec();
}

} // namespace snow_shot::fastwindow
