#include "ui/navigation.hpp"
#include <cstdlib>
using namespace ui;
static void check(bool ok) {
    if (!ok)
        std::abort();
}
int main() {
    Navigation n;
    Input a, down, left, right, stick, back, off;
    a.accept = true;
    down.down = true;
    left.left = true;
    right.right = true;
    stick.stick = 22000;
    back.back = true;
    off.connected = false;
    n.step(a, 0);
    check(!n.connected && !n.detail);
    n.step({}, 10);
    n.step(stick, 20);
    check(n.selected == 7);
    stick.stick = 10000;
    n.step(stick, 389);
    check(n.selected == 7);
    n.step(stick, 390);
    check(n.selected == 6);
    n.step(stick, 520);
    check(n.selected == 5);
    n.step({}, 530);
    for (int i = 0; i < 8; ++i) {
        int id = n.selected;
        n.step(a, 540);
        check(n.detail && n.step(a, 541) == Intent::none);
        n.step(down, 542);
        check(n.selected == id);
        n.step(back, 543);
        check(!n.detail);
        n.step({}, 544);
        n.step(down, 545);
        check(n.selected == (id + 1) % 8);
        n.step({}, 546);
    }
    n.step(a, 600);
    n.step(off, 610);
    check(!n.connected && !n.detail);
    n.step(a, 620);
    n.step({}, 630);
    check(n.connected && !n.detail);
    n.selected = 0;
    n.step(a, 640);
    check(n.detail);
    n.step({}, 650);
    check(n.step(a, 660) == Intent::launch);
    check(n.step(a, 670) == Intent::none);
    n.step(back, 680);
    down.accept = true;
    n.step(down, 690);
    check(!n.detail);
    n.step({}, 691);
    down.up = true;
    n.step(down, 692);
    check(!n.detail);
    Input x, y;
    x.refresh = true;
    y.stats = true;
    check(n.step(x, 693) == Intent::refresh);
    check(n.step(x, 694) == Intent::none);
    check(n.step(y, 695) == Intent::stats);

    // Phase 3: Installation Status action navigation (Verify / Cancel / Refresh / Back)
    n.step({}, 700);
    n.selected = 1;
    n.step(a, 710);
    check(n.detail && n.statusAction == 0);
    n.step({}, 720);
    check(n.step(a, 730, false) == Intent::verify);
    n.step({}, 740);
    check(n.step(a, 750, true) == Intent::cancel);
    n.step({}, 760);
    n.step(right, 770, true);
    check(n.statusAction == 1);
    n.step({}, 780);
    check(n.step(a, 790, false) == Intent::refresh);
    n.step({}, 800);
    n.step(right, 810, false);
    check(n.statusAction == 2);
    n.step({}, 820);
    check(n.step(a, 830, false) == Intent::none && !n.detail);
    n.step({}, 840);
    n.step(a, 850);
    check(n.detail && n.statusAction == 0);
    n.step({}, 860);
    n.step(left, 870);
    check(n.statusAction == 2);
    n.step({}, 875);
    n.step(back, 880);

    // Settings navigation with verified sensitivity support.
    n.step({}, 885);
    n.selected = 2;
    check(n.step(a, 890) == Intent::openSettings && n.detail && n.settingsRow == 0);
    n.setSettingsSensitivity(true);
    n.step({}, 895);
    check(n.step(a, 900) == Intent::settingsToggle);
    n.step({}, 905);
    check(n.step(right, 910) == Intent::settingsToggle && n.lastToggleDir == 1);
    n.step({}, 915);
    check(n.step(left, 917) == Intent::settingsToggle && n.lastToggleDir == -1);
    n.step({}, 918);
    Input downOnly;
    downOnly.down = true;
    for (int r = ui::whammyRow; r <= ui::settingsActionsRow; ++r) {
        n.step(downOnly, 920 + r * 10);
        check(n.settingsRow == r);
        n.step({}, 925 + r * 10);
    }
    check(n.step(a, 995) == Intent::settingsApply);
    n.step({}, 998);
    n.step(right, 1000);
    check(n.settingsAction == 1);
    n.step({}, 1002);
    check(n.step(a, 1005) == Intent::settingsResetSensitivity);
    n.step({}, 1008);
    n.step(right, 1010);
    check(n.settingsAction == 2);
    n.step({}, 1012);
    check(n.step(a, 1015) == Intent::settingsDiscard);
    n.step({}, 1018);
    n.step(right, 1020);
    check(n.settingsAction == 3);
    n.step({}, 1022);
    check(n.step(a, 1025) == Intent::settingsRestore);
    n.step({}, 1028);
    n.step(right, 1030);
    check(n.settingsAction == 4);
    n.step({}, 1035);
    check(n.step(a, 1040) == Intent::none && !n.detail);

    {
        ui::Navigation settingsNav;
        settingsNav.step({}, 0);
        settingsNav.selected = 2;
        check(settingsNav.step(a, 10) == Intent::openSettings);
        settingsNav.settingsChecking = true;
        settingsNav.step({}, 20);
        check(settingsNav.step(right, 30) == Intent::none &&
              settingsNav.settingsRow == ui::controlModeRow);
        settingsNav.step({}, 40);
        settingsNav.settingsChecking = false;
        settingsNav.step(downOnly, 50);
        check(settingsNav.settingsRow == ui::whammyRow);
        settingsNav.step({}, 60);
        settingsNav.step(downOnly, 70);
        check(settingsNav.settingsRow == ui::starPowerRow);
        settingsNav.step({}, 80);
        settingsNav.step(downOnly, 90);
        check(settingsNav.settingsRow == ui::settingsActionsRow);
        settingsNav.step({}, 100);
        settingsNav.step(right, 110);
        check(settingsNav.settingsAction == 2);
        settingsNav.step({}, 120);
        check(settingsNav.step(a, 130) == Intent::settingsDiscard);
        settingsNav.step({}, 140);
        settingsNav.step(left, 150);
        check(settingsNav.settingsAction == 0);
        settingsNav.step({}, 160);
        check(settingsNav.step(a, 170) == Intent::settingsApply);
    }

    // Phase 5: Custom Songs library, delete confirm (default Cancel + Confirm), and Transfer server
    n.step({}, 1045);
    n.selected = 3;
    check(n.step(a, 1050, false, 3) == Intent::openSongs && n.detail &&
          n.songsMode == SongsSubmode::library && n.songIndex == 0 && n.songsAction == 0);
    n.step({}, 1055);
    // Navigate down in song list
    n.step(downOnly, 1060, false, 3);
    check(n.songIndex == 1);
    n.step({}, 1065);
    // Enter Transfer Songs (action 0) and stop with B
    check(n.step(a, 1070, false, 3) == Intent::songsStartTransfer &&
          n.songsMode == SongsSubmode::transfer);
    n.step({}, 1075);
    check(n.step(back, 1080, false, 3) == Intent::songsStopTransfer &&
          n.songsMode == SongsSubmode::library && n.detail);
    n.step({}, 1085);
    // Move to Delete Song (action 1), open confirm -> Cancel is default (0) -> A cancels safely
    n.step(right, 1090, false, 3);
    check(n.songsAction == 1);
    n.step({}, 1095);
    check(n.step(a, 1100, false, 3) == Intent::none &&
          n.songsMode == SongsSubmode::deleteConfirm && n.deleteConfirmBtn == 0);
    n.step({}, 1105);
    check(n.step(a, 1110, false, 3) == Intent::none && n.songsMode == SongsSubmode::library);
    n.step({}, 1115);
    // Open confirm again, move right to Confirm Delete (1), press A -> songsDeleteConfirm
    check(n.step(a, 1120, false, 3) == Intent::none &&
          n.songsMode == SongsSubmode::deleteConfirm && n.deleteConfirmBtn == 0);
    n.step({}, 1125);
    n.step(right, 1130, false, 3);
    check(n.deleteConfirmBtn == 1);
    n.step({}, 1135);
    check(n.step(a, 1140, false, 3) == Intent::songsDeleteConfirm &&
          n.songsMode == SongsSubmode::library);
    n.step({}, 1145);
    // Refresh action (2)
    n.step(right, 1150, false, 3);
    check(n.songsAction == 2);
    n.step({}, 1155);
    check(n.step(a, 1160, false, 3) == Intent::songsRefresh);
    n.step({}, 1165);
    // Back action (3) exits Custom Songs modal
    n.step(right, 1170, false, 3);
    check(n.songsAction == 3);
    n.step({}, 1175);
    check(n.step(a, 1180, false, 3) == Intent::none && !n.detail);

    // Phase 6: Updates modal navigation (Check/Cancel, Download&Install/Restart, Back)
    n.step({}, 1182);
    n.selected = 4;
    check(n.step(a, 1185, false, 0, false, false) == Intent::openUpdates && n.detail &&
          n.updatesAction == 0);
    n.step({}, 1188);
    check(n.step(a, 1190, false, 0, false, false) == Intent::updatesCheck);
    n.step({}, 1192);
    check(n.step(a, 1194, false, 0, true, false) == Intent::updatesCancel);
    n.step({}, 1196);
    check(n.step(back, 1198, false, 0, true, false) == Intent::updatesCancel && n.detail);
    n.step({}, 1200);
    n.step(right, 1202, false, 0, false, false);
    check(n.updatesAction == 1);
    n.step({}, 1204);
    check(n.step(a, 1206, false, 0, false, false) == Intent::updatesInstall);
    n.step({}, 1208);
    check(n.step(a, 1210, false, 0, false, true) == Intent::updatesRestart);
    n.step({}, 1212);
    // Back action (2) exits Updates modal
    n.step(right, 1214, false, 0, false, false);
    check(n.updatesAction == 2);
    n.step({}, 1216);
    check(n.step(a, 1218, false, 0, false, false) == Intent::none && !n.detail);

    // Phase 7: Achievements Viewer navigation (Up/Down browse, Left/Right filter, X refresh, B back)
    n.step({}, 1220);
    n.selected = 5;
    check(n.step(a, 1222, false, 0, false, false, 5) == Intent::openAchievements && n.detail &&
          n.achFilter == 0 && n.achIndex == 0);
    n.step({}, 1224);
    n.step(downOnly, 1226, false, 0, false, false, 5);
    check(n.achIndex == 1);
    n.step({}, 1228);
    check(n.step(right, 1230, false, 0, false, false, 5) == Intent::achievementsFilter &&
          n.achFilter == 1 && n.achIndex == 0);
    n.step({}, 1232);
    check(n.step(right, 1234, false, 0, false, false, 5) == Intent::achievementsFilter &&
          n.achFilter == 2 && n.achIndex == 0);
    n.step({}, 1236);
    check(n.step(x, 1238, false, 0, false, false, 5) == Intent::achievementsRefresh);
    n.step({}, 1240);
    check(n.step(back, 1242, false, 0, false, false, 5) == Intent::none && !n.detail);

    Input plus;
    plus.quit = true;
    check(n.step(plus, 1250) == Intent::exit);
}
