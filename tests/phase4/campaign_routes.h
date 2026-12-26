/* Hand-authored routes expressed in game units. The final argument of walk
 * requests braking. Travel and attack durations are upper bounds. A missed
 * waypoint or a late target can cost the rest of a route. */

static void mik01(void)
{
    walk(1290, 1980, 6, 1750, 0);
    walk(1382, 1960, 6, 600, 0);
}

static void oasis1(void)
{
    const int poles[][3] = {
        {3, -194, 163}, {112, -25, 128}, {99, 143, 103}, {136, 270, 78},
        {138, 545, 128}, {120, 687, 103}, {-21, 927, 178},
        {-40, 1448, 387}, {101, 1688, 462}, {55, 2007, 475},
        {-10, 2152, 508}, {78, 2200, 490}, {-129, 2169, 475}
    };
    rest(25);
    for (int i = 0; i < 13; ++i) {
        if (i == 7) {
            rest(60);
            fly_to(89, 1066, 300, 5, 15, 230);
            rest(230);
            walk(-10, 1305, 6, 450, 1);
            rest(40);
        } else if (i == 9) {
            fly_to(0, 1787, 446, 6, 15, 152);
            rest(18);
            walk(35, 1832, 6, 120, 1);
            walk(14, 1928, 6, 210, 1);
            rest(67);
        }
        fly_to(poles[i][0], poles[i][1], poles[i][2], 5, i < 9 ? 50 : 45,
               i < 7 ? 448 : i < 9 ? 395 : 390);
        rest(i < 7 ? 212 : i < 9 ? 245 : 231);
    }
    if (sim->counters[0] != 14) fail("incomplete obstacle course");
}

static void oasis2(void)
{
    /* Moving targets, cave, track, aircraft, then two timed charges. */
    rest(24);
    fire_at(STRUCTURE, 6, 0, PRIMARY, 185, 0, -20, -20, 0);
    fly_to(-384, -64, 100, 5, 27, 270);
    rest(18);
    fire_at(STRUCTURE, 7, 0, PRIMARY, 190, 0, 16, 16, 0);
    rest(232);
    fly_to(-192, 192, 125, 5, 35, 300);
    rest(20);
    walk(22, 83, 6, 15, 0);
    rest(20);
    fire_at(STRUCTURE, 8, 0, PRIMARY, 180, 0, 18, 18, 0);
    rest(175);
    fly_to(-97, 435, 94, 5, 42, 280);
    rest(25);
    walk(-103, 492, 6, 163, 1);
    rest(18);
    fire_at(STRUCTURE, 0, 0, PRIMARY, 42, 0, 0, 0, 7.5);
    walk(-103, 545, 6, 80, 1);
    walk(-44, 576, 6, 135, 1);
    rest(15);
    fire_at(PLACE, 0, 0, PRIMARY, 40, 0, 39, 629, 107);
    walk(-14, 611, 6, 112, 1);
    rest(15);
    fire_at(STRUCTURE, 1, 0, PRIMARY, 65, 0, 0, 0, -8);
    walk(16, 612, 6, 75, 1);
    rest(20);
    fire_at(STRUCTURE, 3, 0, PRIMARY, 51, 0, 7, 0, -6);
    walk(81, 560, 6, 174, 1);
    walk(92, 438, 6, 200, 1);
    rest(24);
    fly_to(256, 191, 100, 5, 38, 340);
    rest(248);
    fly_to(449, -129, 150, 5, 30, 377);
    rest(20);
    walk(423, -110, 6, 45, 1);
    rest(20);
    fire_at(STRUCTURE, 5, 0, PRIMARY, 190, 17, 0, 0, 4);
    rest(75);
    engage(1, 0, FIRE(1), 1020, 15);
    fly_to(234, -207, 104, 5, 43, 301);
    rest(210);
    fly_to(154, -288, 164, 5, 41, 172);
    rest(50);
    hold(FIRE(4), 1);
    fly_to(-38, -416, 185, 5, 33, 215);
    rest(165);
    hold(FIRE(4), 1);
    fly_to(115, -265, 114, 5, 21, 202);
    rest(246);
    if (sim->trigger_fire_count[7] != 2) fail("both silos must fall");
}

static void oasis3(void)
{
    engage(0, 0, FIRE(2), 310, 20);
    rest(1130);
    engage(2, 0, FIRE(1), 540, 0);
}

static void oasis4(void)
{
    fly_to(450, -475, 128, 5, 40, 350);
    rest(200);
    fly_to(272, -360, 160, 5, 40, 350);
    rest(216);
    fly_to(39, -236, 183, 5, 32, 350);
    rest(230);
    fly_to(-240, -123, 178, 5, 35, 330);
    rest(200);
    fly_to(-283, -68, 181, 5, 40, 125);
    rest(175);
    fly_to(-256, -345, 165, 5, 47, 350);
    rest(250);
    fly_to(-223, -630, 154, 5, 55, 350);
    rest(216);
    fly_to(-96, -812, 77, 5, 40, 286);
    rest(3200);
}

static void oasis5(void)
{
    rest(18);
    engage(1, 0, FIRE(1), 88, 0);
    for (int i = 0; i < 2; ++i) engage(2, i, FIRE(1), 104, 16);
    for (int i = 0; i < 2; ++i) engage(3, i, PRIMARY, 84, 0);
    rest(12000); /* Hold until evacuation. */
}

static void oasis6(void)
{
    /* Reach the first bridge and refuel in the maintenance shafts. */
    walk(-331, -231, 6, 230, 1);
    walk(-60, -12, 5, 310, 0);
    walk(146, 25, 5, 310, 0);
    walk(245, 256, 5, 310, 0);
    hold(JETS, 93);
    fly_to(220, 383, 126, 5, 4, 141);
    engage(11, 0, FIRE(1), 100, 0);
    hold(OW_SIM_ACT_FORWARD | OW_SIM_ACT_STRAFE_LEFT, 12);
    walk(218, 400, 6, 88, 0);
    fly_to(210, 427, -14, 2.6, 0, 160);
    walk(212, 463, 1.2, 83, 1);
    hold(JETS, 89);
    fly_to(178, 480, 91, 5, 1, 96);
    walk(117, 564, 6, 169, 1);
    rest(120);
    hold(JETS, 80);
    fly_to(110, 684, 158, 5, 2, 120);
    engage(16, 0, FIRE(1), 112, 0);
    rest(115);

    /* Drop a charge at each regulator. */
    fly_to(43, 887, 132, 5, 13, 161);
    rest(42);
    hold(FIRE(4), 1);
    fly_to(-121, 888, 135, 5, 36, 162);
    rest(129);
    hold(FIRE(4), 1);
    fly_to(-40, 747, 134, 5, 17, 176);
    rest(147);
    hold(FIRE(4), 1);
    fly_to(109, 687, 159, 5, 31, 186);
    rest(180);

    /* Escape through the shafts and over the guard tower. */
    walk(135, 664, 5, 63, 0);
    walk(134, 610, 5, 63, 0);
    fly_to(112, 556, 61, 5, 5, 142);
    rest(18);
    walk(142, 568, 5, 47, 0);
    walk(140, 535, 5, 47, 0);
    fly_to(187, 466, 85, 5, 5, 114);
    rest(171);
    fly_to(219, 428, 134, 5, 6, 105);
    fly_to(217, 393, 131, 3, 2, 59);
    walk(218, 282, 6, 151, 0);
    walk(282, 280, 5, 165, 0);
    walk(359, 210, 5, 165, 0);
    engage(12, 1, FIRE(1), 66, 0);
    walk(340, 153, 5, 91, 0);
    walk(332, 127, 5, 91, 0);
    hold(JETS, 32);
    fly_to(157, 53, 40, 5, 85, 239);
    walk(146, 25, 5, 318, 0);
    walk(-60, -12, 5, 318, 0);
    walk(-331, -231, 5, 318, 0);
    walk(-222, -365, 5, 318, 0);
    if (sim->trigger_fire_count[6] != 3 || sim->countdown_remaining_us <= 0)
        fail("reactor or escape");
}

static void oasis7(void)
{
    /* Descend to the bottom floor and take the key. */
    walk(14, 46, 5, 251, 0);
    walk(9, -92, 5, 251, 0);
    walk(9, -140, 5, 251, 0);
    walk(47, -288, 5, 251, 0);
    walk(0, -314, 5, 251, 0);
    rest(165);
    walk(6, -243, 6, 87, 1);
    for (int i = 0; i < 3; ++i) engage(8, i, FIRE(2), 49, 0);
    walk(5, -35, 5, 231, 0);
    walk(12, 18, 5, 231, 0);
    walk(15, 52, 5, 132, 0);
    walk(16, 115, 5, 132, 0);
    walk(0, 157, 1, 70, 1);
    if (!sim->doors.has_key[0]) fail("no freight lift keycard");
    for (int i = 0; i < 3; ++i) engage(7, i, FIRE(2), 48, 0);

    /* Climb twice with a stop for the health pack on the landing. */
    walk(0, 44, 5, 180, 1);
    rest(20);
    hold(JETS, 112);
    move_to(0, 93, 0, 6, 0, 34, 0, 0, JETS);
    walk(0, 85, 6, 59, 1);
    rest(261);
    walk(-3, 166, 1, 135, 1);
    walk(0, 85, 4, 115, 1);
    rest(35);
    walk(0, 49, 4, 35, 1);
    hold(JETS, 112);
    move_to(0, 106, 0, 6, 0, 36, 0, 0, JETS);
    walk(0, 203, 6, 221, 0);
    walk(30, 194, 1.1, 95, 1);
    rest(414);
    for (int i = 0; i < 2; ++i) engage(11, i, FIRE(2), 61, 0);
    engage(10, 0, FIRE(2), 57, 0);
    engage(10, 1, FIRE(1), 101, 0);
    rest(5080);
    if (sim->doors.lift_stage != 4) fail("freight lift did not reach the roof");
}

static void anub01(void)
{
    /* Follow the beacons through the lower passages. */
    walk(-150, -367, 5, 326, 0);
    walk(-122, -271, 5, 326, 0);
    walk(-308, -271, 5, 326, 0);
    walk(-508, -70, 5, 326, 0);
    walk(-534, -57, 5, 326, 0);
    walk(-509, 37, 5, 326, 0);
    fly_to(-484, 136, 507, 5, 40, 160);
    rest(180);
    fly_to(-331, 127, 532, 5, 52, 243);
    rest(151);
    fly_to(-262, 139, 566, 5, 25, 148);
    rest(200);

    /* Climb the shaft and cross to the eastern ledge. */
    hold(JETS, 104);
    fly_to(-85, 24, 566, 5, 50, 222);
    rest(335);
    walk(-176, 188, 6, 97, 1);
    fly_to(-39, 238, 503, 5, 15, 231);
    walk(32, 277, 5, 317, 0);
    walk(43, 11, 5, 317, 0);
    fly_to(-55, 15, 565, 5, 21, 161);
    rest(174);
    fly_to(122, -91, 532, 5, 21, 210);
    rest(135);
    fly_to(269, 42, 469, 5, 43, 237);
    rest(230);
    fly_to(516, 119, 471, 5, 2, 221);
    walk(535, 194, 6, 90, 1);
    walk(501, 162, 5, 102, 1);
    walk(538, 197, 5, 102, 1);
    rest(65);
    fly_to(703, 258, 472, 5, 18, 193);
    rest(155);
    fly_to(685, 383, 472, 5, 14, 185);
    fly_to(660, 448, 468, 5, 17, 109);
    rest(80);

    /* Fight through the upper galleries and the last ambush. */
    engage(12, 0, FIRE(2), 86, 0);
    fly_to(495, 440, 471, 5, 6, 167);
    engage(19, 0, FIRE(1), 98, 0);
    rest(320);
    walk(487, 519, 5, 90, 0);
    walk(480, 547, 5, 90, 0);
    fly_to(457, 702, 506, 5, 15, 174);
    rest(173);
    move_to(463, 851, 515, 5, 18, 147, 0, 1, 0);
    fly_to(413, 839, 503, 5, 13, 101);
    rest(205);
    fly_to(267, 839, 503, 5, 16, 159);
    rest(188);
    fly_to(200, 740, 469, 5, 21, 129);
    for (int i = 0; i < 3; ++i) engage(11, i, FIRE(1), 58, 2);
    walk(224, 716, 3, 72, 0);
    walk(234, 687, 3, 72, 0);
    walk(239, 671, 3, 72, 0);
    walk(261, 661, 3, 72, 0);
    fly_to(263, 532, 425, 5, 7, 166);
    engage(13, 0, FIRE(1), 125, 2);
    walk(226, 549, 1.2, 99, 1);
    engage(10, 0, FIRE(1), 41, 0);
    walk(246, 602, 5, 93, 1);
    walk(260, 647, 5, 93, 1);
    engage(9, 0, PRIMARY, 44, 0);
    fly_to(219, 695, 473, 5, 8, 158);
    walk(197, 736, 6, 96, 1);
    rest(170);
    fly_to(239, 695, 472, 5, 8, 153);
    walk(197, 737, 6, 128, 0);

    /* Return west to the last beacon. */
    fly_to(4, 820, 472, 5, 18, 196);
    rest(95);
    walk(-4, 803, 5, 243, 0);
    walk(-203, 807, 5, 243, 0);
    walk(-231, 805, 4, 74, 0);
    walk(-225, 864, 4, 74, 0);
    walk(-200, 858, 4, 74, 0);
    if (sim->counters[0] != 0) fail("missed a beacon");
}

static void anub02(void)
{
    /* Land on the first two silos and get clear of the timed charges. */
    fly_to(-2016, 436, 1320, 5, 48, 390);
    rest(28);
    hold(FIRE(4), 1);
    rest(166);
    walk(-1730, 612, 6, 309, 1);
    fly_to(-1505, 870, 1265, 5, 40, 350);
    rest(205);
    fly_to(-1326, 1186, 1320, 5, 55, 289);
    rest(6);
    hold(FIRE(4), 1);
    rest(77);
    walk(-1215, 1010, 6, 207, 1);
    rest(155);
    fly_to(-974, 826, 1229, 5, 19, 253);
    rest(246);
    fly_to(-709, 585, 1201, 5, 9, 300);
    rest(235);
    fly_to(-525, 643, 1224, 5, 25, 205);
    rest(197);
    fly_to(-375, 764, 1097, 5, 24, 350);
    rest(149);

    /* Clear the approach and mine the two central silos. */
    move_to(-157, 447, 1200, 5, 15, 317, 0, 1, 0);
    walk(-78, 358, 1.3, 142, 1);
    fly_to(-78, 358, 1301, 1.3, 1, 117);
    engage(31, 0, FIRE(1), 72, 0);
    walk(-78, 358, 1.3, 41, 1);
    walk(-76, 357, 0.9, 8, 0);
    rest(69);
    fly_to(71, 339, 1239, 5, 9, 179);
    hold(FIRE(4), 1);
    walk(-336, 110, 6, 260, 0);
    fly_to(-336, 110, 1192, 2, 58, 311);
    rest(274);
    walk(-179, -157, 6, 290, 0);
    fly_to(24, -372, 1250, 5, 33, 303);
    hold(FIRE(4), 1);
    walk(-96, -297, 6, 130, 0);
    fly_to(-270, -292, 1208, 5, 11, 219);
    rest(205);

    /* Return to defend the science ship against the ambush. */
    fly_to(-512, -512, 1193, 1.5, 12, 299);
    rest(160);
    fly_to(-270, -245, 1229, 5, 24, 335);
    rest(174);
    walk(-200, -45, 6, 250, 1);
    rest(79);
    for (int i = 0; i < 2; ++i) engage(22, i, FIRE(2), 85, 2);

    /* Climb to the super silo, plant two charges and evacuate. */
    walk(-145, 274, 6, 369, 0);
    fly_to(36, 424, 1196, 5, 81, 237);
    rest(240);
    fly_to(186, 625, 1207, 5, 30, 235);
    rest(237);
    fly_to(441, 695, 1196, 5, 22, 244);
    rest(215);
    fly_to(560, 832, 1197, 5, 28, 185);
    rest(211);
    fly_to(559, 1144, 1153, 5, 39, 245);
    rest(213);
    fly_to(846, 1294, 1264, 3, 12, 294);
    hold(FIRE(4), 1);
    engage(24, 0, FIRE(1), 103, 10);
    hold(FIRE(4), 1);
    walk(675, 1357, 6, 196, 1);
    rest(176);
    if (sim->counters[0] != 5 || !sim->units[21].alive) fail("silos or science ship");
}

static void anub03(void)
{
    /* Intercept the first two flyers. Bank left for the ammunition pickup. */
    rest(620);
    hold(OW_SIM_ACT_GLIDER, 1);
    engage(1, 0, FIRE(2) | OW_SIM_ACT_LOCK | JETS, 114, 0);
    engage(14, 0, FIRE(2) | OW_SIM_ACT_LOCK | JETS, 114, 0);
    walk(0, 20, 6, 14, 0);
    hold(OW_SIM_ACT_GLIDER, 1);
    rest(430);
    for (int i = 0; i < 4; ++i) send_controls(0, -150, 0);
    rest(184);
    hold(OW_SIM_ACT_GLIDER, 1);
    fly_to(-424, -790, 503, 1.3, 10, 284);
    rest(1057);
    for (int i = 0; i < 2; ++i) engage(2, i, FIRE(1), 89, 7);
    rest(289);

    /* Cross to the first defenders and resupply before the next flight. */
    move_to(456, -248, 0, 6, 0, 93, 0, 0, JETS);
    hold(OW_SIM_ACT_GLIDER, 1);
    rest(513);
    hold(OW_SIM_ACT_GLIDER, 1);
    fly_to(318, -348, 423, 5, 21, 135);
    for (int i = 0; i < 3; ++i) engage(10, i, FIRE(1), 116, 8);
    walk(418, -304, 1.3, 119, 1);
    walk(418, -304, 0.75, 6, 0);
    walk(540, -344, 1.3, 128, 1);
    walk(540, -344, 0.75, 6, 0);
    walk(484, -224, 1.3, 156, 1);
    walk(484, -224, 0.75, 6, 0);
    for (int i = 0; i < 2; ++i) engage(3, i, FIRE(1), 102, 6);

    /* Use the glider for the long crossings and jets to land. */
    move_to(-808, 1032, 0, 6, 0, 129, 0, 0, JETS);
    hold(OW_SIM_ACT_GLIDER, 1);
    rest(448);
    send_controls(0, 0, 229);
    rest(331);
    hold(OW_SIM_ACT_GLIDER, 1);
    fly_to(-705, 942, 446, 5, 24, 155);
    for (int i = 0; i < 3; ++i) engage(11, i, FIRE(1), 117, 4);
    move_to(16, 2016, 0, 6, 0, 137, 0, 0, JETS);
    hold(OW_SIM_ACT_GLIDER, 1);
    rest(400);
    send_controls(0, 0, 224);
    rest(285);
    hold(OW_SIM_ACT_GLIDER, 1);
    fly_to(15, 1939, 505, 5, 9, 136);
    for (int i = 0; i < 2; ++i) engage(13, i, FIRE(1), 111, 6);
    rest(36);

    /* Detour to the ammunition ledge on the way to the fort. */
    move_to(91, 3734, 0, 6, 0, 140, 0, 0, JETS);
    hold(OW_SIM_ACT_GLIDER, 1);
    rest(425);
    send_controls(0, 0, 224);
    rest(36);
    hold(OW_SIM_ACT_GLIDER, 1);
    fly_to(761, 2462, 431, 1.2, 7, 155);
    rest(310);
    move_to(732, 3975, 0, 6, 0, 147, 0, 0, JETS);
    hold(OW_SIM_ACT_GLIDER, 1);
    rest(410);
    send_controls(0, 0, 229);
    rest(489);
    hold(OW_SIM_ACT_GLIDER, 1);
    fly_to(872, 4305, 518, 5, 9, 356);
    rest(128);
    walk(851, 4410, 5, 175, 1);
    walk(699, 4424, 5, 175, 1);

    /* Disable the nearest turret, then land on its platform. */
    engage(5, 0, FIRE(2) | OW_SIM_ACT_LOCK, 117, 0);
    rest(78);
    walk(665, 4501, 6, 104, 1);
    move_to(359, 4604, 0, 6, 0, 116, 0, 0, JETS);
    hold(OW_SIM_ACT_GLIDER, 1);
    rest(185);
    hold(OW_SIM_ACT_GLIDER, 1);
    fly_to(357, 4604, 633, 3, 1, 61);
    rest(171);
    engage(4, 0, FIRE(2) | OW_SIM_ACT_LOCK, 83, 0);
    rest(119);
    engage(6, 0, FIRE(2) | OW_SIM_ACT_LOCK, 83, 0);
    rest(87);
    move_to(18, 4296, 0, 6, 0, 111, 0, 0, JETS);
    hold(OW_SIM_ACT_GLIDER, 1);
    rest(266);
    hold(OW_SIM_ACT_GLIDER, 1);
    fly_to(18, 4296, 683, 3, 7, 154);
    rest(297);

    /* Land on the far gun and use the rifle to save the last two missiles. */
    move_to(-396, 4503, 0, 6, 0, 48, 0, 0, JETS);
    hold(OW_SIM_ACT_GLIDER, 1);
    rest(416);
    hold(OW_SIM_ACT_GLIDER, 1);
    fly_to(-396, 4503, 638, 3, 3, 94);
    engage(8, 0, FIRE(1), 129, 0);
    rest(77);
    engage(7, 0, FIRE(2) | OW_SIM_ACT_LOCK, 82, 0);
    rest(113);

    /* Clear the last defenders and cover the allied strike. */
    move_to(316, 3856, 0, 6, 0, 116, 0, 0, JETS);
    hold(OW_SIM_ACT_GLIDER, 1);
    rest(388);
    send_controls(0, 0, 203);
    rest(189);
    hold(OW_SIM_ACT_GLIDER, 1);
    fly_to(314, 3860, 505, 5, 1, 209);
    for (int i = 0; i < 2; ++i) engage(12, i, FIRE(1), 103, 3);
    rest(1780);
    if (sim->counters[0] || !sim->trigger_fire_count[11]) fail("air strike incomplete");
}

static void anub04(void)
{
    /* Health and the first guard post. */
    walk(56, -719, 5, 461, 0);
    walk(-37, -315, 5, 461, 0);
    walk(-237, -138, 5, 461, 0);
    walk(-300, -21, 6, 247, 0);
    walk(-280, 247, 6, 247, 0);
    walk(-217, 381, 6, 247, 0);
    walk(-61, 467, 6, 139, 0);
    walk(63, 423, 1.3, 171, 1);
    walk(63, 423, 0.75, 6, 0);
    fly_to(42, 598, -491, 5, 13, 154);
    for (int i = 0; i < 2; ++i) engage(5, i, FIRE(2), 89, 3);
    walk(91, 841, 6, 275, 0);
    walk(154, 1133, 6, 279, 0);
    for (int i = 0; i < 2; ++i) engage(9, i, PRIMARY, 41, 5);

    /* Feather the jets on the descent. Fire down on the mortar team. */
    walk(166, 1149, 6, 165, 0);
    fly_to(267, 1338, -605, 5, 17, 196);
    fly_to(294, 1467, -726, 5, 7, 164);
    fly_to(273, 1550, -816, 5, 15, 113);
    engage(10, 2, FIRE(2), 24, 5);
    fly_to(238, 1634, -906, 5, 20, 113);
    fly_to(184, 1748, -998, 5, 7, 138);
    engage(7, 0, PRIMARY, 81, 4);
    fly_to(147, 1835, -1063, 5, 5, 102);
    fly_to(97, 1954, -1110, 5, 2, 154);
    rest(154);
    walk(49, 2093, 6, 92, 0);
    engage(11, 0, FIRE(2), 38, 1);
    engage(11, 1, PRIMARY, 67, 0);
    engage(11, 2, PRIMARY, 61, 0);
    fly_to(25, 2215, -1269, 5, 12, 205);

    /* Fight uphill, then recharge before the drop into the hive. */
    walk(-7, 2319, 6, 144, 0);
    walk(-97, 2443, 6, 96, 0);
    fly_to(-103, 2445, -1101, 5, 8, 56);
    for (int i = 0; i < 2; ++i) engage(6, i, FIRE(1), 58, 2);
    rest(55);
    fly_to(-210, 2542, -1068, 5, 4, 191);
    walk(-226, 2633, 6, 118, 1);
    rest(245);

    /* Fall through the shaft and brake above the guards. */
    walk(-207, 2840, 6, 188, 0);
    fly_to(-193, 2874, -1960, 5, 11, 152);
    engage(14, 0, FIRE(2), 33, 1);
    engage(14, 1, FIRE(1), 79, 2);
    engage(15, 0, PRIMARY, 112, 0);
    fly_to(-325, 2982, -2058, 5, 5, 168);
    fly_to(-512, 3180, -2054, 5, 13, 251);
    walk(-491, 3301, 6, 148, 0);

    /* Clear the lake and hold the crest against the advancing defenders. */
    for (int i = 0; i < 4; ++i) engage(16, i, PRIMARY, 32, 2);
    rest(176);
    hold(JETS, 17);
    engage(17, 1, FIRE(2), 46, 9);
    for (int i = 0; i < 3; ++i) engage(17, i, PRIMARY, 51, 5);
    hold(JETS, 22);
    engage(17, 0, PRIMARY, 91, 7);
    fly_to(-488, 3417, -2114, 5, 6, 145);
    fly_to(-501, 3552, -2179, 5, 8, 178);

    /* Break the barrier across the side passage to reach the supply cache. */
    walk(-448, 3835, 6, 207, 0);
    fly_to(-397, 3910, -2267, 5, 18, 115);
    fly_to(-329, 3960, -2250, 5, 9, 77);
    engage(19, 0, FIRE(1) | JETS, 25, 4);
    engage(19, 0, FIRE(1), 68, 4);
    fly_to(-190, 3978, -2285, 5, 4, 163);
    fly_to(-21, 4069, -2394, 5, 25, 178);
    walk(55, 4082, 6, 106, 0);
    fire_at(PLACE, 0, 0, PRIMARY, 89, 0, 25, 4113, -2416);
    walk(4, 4269, 6, 208, 0);
    walk(-59, 4268, 1.3, 107, 1);
    walk(-59, 4268, 0.75, 6, 0);
    walk(-57, 4280, 1.3, 51, 1);
    walk(-57, 4280, 0.75, 6, 0);
    walk(-74, 4284, 1.3, 50, 1);
    walk(-74, 4284, 0.75, 6, 0);
    walk(21, 4226, 6, 151, 0);
    walk(29, 4092, 6, 151, 0);

    /* Return to the ledge and follow the corridor to the crossfire. */
    fly_to(94, 3926, -2293, 5, 5, 164);
    engage(20, 0, PRIMARY, 66, 1);
    walk(103, 3761, 6, 129, 0);
    engage(24, 1, FIRE(1), 55, 3);
    fly_to(143, 3733, -2222, 5, 2, 110);
    engage(24, 0, FIRE(1), 57, 4);
    engage(21, 0, PRIMARY, 75, 4);
    walk(156, 3604, 6, 216, 0);
    walk(214, 3437, 6, 216, 0);
    walk(305, 3362, 6, 216, 0);
    walk(630, 3210, 6, 208, 0);
    for (int i = 0; i < 3; ++i) engage(22, i, PRIMARY, 29, 5);
    walk(630, 3210, 6, 371, 0);
    walk(752, 3298, 6, 371, 0);
    walk(841, 3498, 6, 371, 0);

    /* Clear both squads. Plant a proximity mine and back away firing. */
    engage(27, 0, FIRE(2), 42, 0);
    for (int i = 0; i < 3; ++i) engage(27, i, PRIMARY, 42, 0);
    engage(28, 0, PRIMARY, 82, 0);
    hold(FIRE(4), 1);
    rest(86);
    engage(29, 1, FIRE(1) | OW_SIM_ACT_BACK, 74, 5);
    engage(29, 0, PRIMARY | OW_SIM_ACT_BACK, 84, 4);
    engage(29, 0, FIRE(1) | OW_SIM_ACT_BACK, 70, 3);
    engage(29, 0, PRIMARY, 61, 4);

    /* Hold the ridge, then collect health and descend to the exit. */
    rest(72);
    engage(23, 0, PRIMARY, 251, 6);
    engage(23, 1, PRIMARY, 234, 5);
    rest(111);
    engage(25, 2, FIRE(2), 22, 3);
    for (int i = 0; i < 4; ++i) engage(25, i, PRIMARY, 88, 5);
    engage(25, 0, PRIMARY, 123, 1);
    rest(120);
    engage(25, 1, PRIMARY, 128, 6);
    rest(116);
    fly_to(961, 3645, -2203, 5, 6, 218);
    walk(958, 3649, 1.3, 94, 1);
    walk(958, 3649, 0.75, 6, 0);
    fly_to(868, 3832, -2239, 5, 11, 253);
    fly_to(829, 3978, -2244, 5, 7, 163);
    fly_to(807, 4149, -2436, 5, 5, 204);
    rest(109);
    fly_to(841, 4162, -2286, 5, 1, 123);
    fly_to(818, 4186, -2440, 5, 1, 118);
    walk(807, 4149, 6, 118, 0);
    if (sim->counters[0] != 6) fail("exit or defenders incomplete");
}

static void anub05(void)
{
    /* Drop into the upper passages. Descend twice through the northern shafts. */
    fly_to(-170, 257, -225, 5, 3, 117);
    walk(-225, 257, 6, 123, 0);
    walk(-258, 355, 6, 123, 0);
    walk(-253, 408, 6, 123, 0);
    walk(-217, 451, 6, 123, 0);
    fly_to(-222, 450, -362, 5, 3, 95);
    walk(-250, 416, 6, 106, 0);
    walk(-263, 358, 6, 106, 0);
    walk(-214, 320, 6, 106, 0);
    fly_to(-198, 303, -510, 5, 4, 103);
    walk(-188, 278, 6, 85, 0);
    walk(-196, 231, 6, 85, 0);
    walk(-179, 223, 6, 85, 0);
    walk(-184, 193, 5, 67, 0);
    walk(-176, 177, 5, 67, 0);

    /* Follow the lower passage south and jet up its far shaft. */
    fly_to(-196, 141, -513, 5, 4, 71);
    walk(-178, 91, 5, 114, 0);
    walk(-155, 67, 5, 114, 0);
    fly_to(-177, 25, -503, 5, 2, 93);
    walk(-171, 0, 5, 107, 0);
    walk(-198, -17, 5, 107, 0);
    walk(-228, -10, 5, 107, 0);
    walk(-268, 2, 5, 107, 0);
    rest(85);
    fly_to(-266, 2, -369, 5, 1, 188);
    walk(-232, -6, 6, 146, 0);
    walk(-169, 3, 6, 146, 0);
    walk(-131, 11, 6, 146, 0);
    walk(-59, 16, 6, 146, 0);

    /* Enter the central shaft from the east. */
    walk(-62, 94, 5, 142, 0);
    walk(-52, 143, 5, 142, 0);
    walk(-50, 206, 5, 142, 0);
    fly_to(-52, 246, -361, 5, 5, 115);
    walk(-146, 256, 6, 103, 0);
    fly_to(-148, 259, -626, 5, 3, 231);
    fly_to(-148, 258, -774, 5, 3, 128);
    rest(171);

    /* Land on a guard platform. Use flechettes, grenades, then the rifle. */
    fly_to(100, 193, -741, 5, 58, 297);
    engage(2, 0, FIRE(1), 245, 0);
    engage(2, 0, FIRE(2), 386, 0);
    engage(2, 0, PRIMARY, 312, 0);
    if (!sim->trigger_fire_count[9] || sim->units[2].alive) fail("queen encounter");
}

static const route routes[] = {
    {"mik01", 0, mik01},
    {"oasis1", 21, oasis1},
    {"oasis2", 8, oasis2},
    {"oasis3", 6, oasis3},
    {"oasis4", 5, oasis4},
    {"oasis5", 32, oasis5},
    {"oasis6", 15, oasis6},
    {"oasis7", 5, oasis7},
    {"anub01", 5, anub01},
    {"anub02", 0, anub02},
    {"anub03", 12, anub03},
    {"anub04", 29, anub04},
    {"anub05", 1, anub05}
};
