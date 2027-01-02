// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef SNOW_SHOT_FASTWINDOW_OVERRIDE_BADGE_H
#define SNOW_SHOT_FASTWINDOW_OVERRIDE_BADGE_H

#include "snow_shot/fastwindow/launch_config.h"

#include <QObject>
#include <QPointer>

class QMainWindow;
class QPushButton;

namespace snow_shot::fastwindow {

class OverrideBadgeController final : public QObject {
    Q_OBJECT

  public:
    static OverrideBadgeController* attachIfNeeded(QMainWindow* window, const LaunchConfig& config);
    ~OverrideBadgeController() override;

  protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

  private:
    OverrideBadgeController(QMainWindow* window, LaunchConfig config);

    void applyThemeStyling();
    void repositionBadge();
    void openDetailsDialog();
    [[nodiscard]] bool isDarkWindowTheme() const;

    QPointer<QMainWindow> m_window;
    QPointer<QPushButton> m_badge;
    LaunchConfig m_config;
};

} // namespace snow_shot::fastwindow

#endif // SNOW_SHOT_FASTWINDOW_OVERRIDE_BADGE_H
