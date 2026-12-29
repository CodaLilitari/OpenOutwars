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

static void rag01(void)
{
    /* Reach LaDiabla and collect the charges. */
    fly_to(522, -308, 130, 5, 74, 292);
    rest(271);
    walk(452, -152, 6, 128, 0);
    for (int i = 0; i < 2; ++i) engage(5, i, FIRE(3) | OW_SIM_ACT_LOCK, 96, 6);
    engage(5, 1, FIRE(2), 90, 3);
    fly_to(407, -23, 145, 5, 11, 246);
    walk(313, 71, 6, 256, 0);
    walk(150, 174, 6, 256, 0);
    for (int i = 0; i < 2; ++i) engage(19, i, FIRE(2), 80, 3);
    for (int i = 0; i < 2; ++i) engage(20, i, FIRE(2), 61, 4);
    fly_to(-7, 305, 138, 5, 19, 198);
    walk(10, 350, 6, 157, 0);
    walk(-26, 474, 6, 157, 0);
    fly_to(-24, 474, 150, 5, 26, 116);
    rest(181);

    /* Lead her back to the patrol route. */
    walk(31, 429, 6, 58, 0);
    fly_to(156, 458, 126, 5, 18, 207);
    walk(10, 350, 6, 103, 0);
    walk(2, 286, 6, 103, 0);
    fly_to(124, 420, 115, 5, 23, 179);
    walk(168, 514, 5, 205, 0);
    walk(229, 640, 5, 205, 0);
    walk(326, 738, 5, 205, 0);
    fly_to(417, 559, 120, 5, 23, 172);
    rest(218);
    fly_to(373, 749, 136, 5, 6, 262);
    rest(49);
    walk(366, 804, 6, 174, 0);
    walk(441, 931, 6, 71, 0);
    engage(6, 1, FIRE(2), 42, 4);
    for (int i = 0; i < 4; ++i) engage(6, i, PRIMARY, 54, 4);

    /* Stay on the inside of the curved path across the ice. */
    fly_to(646, 1025, 111, 5, 28, 252);
    walk(674, 1074, 6, 158, 0);
    walk(713, 1133, 6, 158, 0);
    walk(761, 1195, 6, 158, 0);
    walk(793, 1284, 5, 229, 0);
    walk(956, 1268, 5, 229, 0);
    walk(1103, 1152, 5, 229, 0);
    walk(1241, 1078, 5, 229, 0);
    walk(1412, 995, 5, 229, 0);
    walk(1614, 997, 5, 229, 0);
    for (int i = 0; i < 2; ++i) engage(13, i, PRIMARY, 65, 3);
    walk(1746, 1027, 6, 237, 0);
    fly_to(1944, 1147, 134, 5, 7, 259);
    rest(219);
    fly_to(2050, 1292, 137, 5, 19, 226);
    rest(122);
    walk(2142, 1378, 6, 164, 0);
    rest(106);
    fly_to(2212, 1482, 171, 5, 83, 192);
    walk(2231, 1629, 6, 284, 0);
    walk(2259, 1752, 5, 205, 0);
    walk(2298, 1890, 5, 205, 0);
    walk(2323, 1944, 6, 98, 1);
    rest(44);

    /* Defend the last crossing. */
    fly_to(2275, 2167, 135, 5, 11, 241);
    for (int i = 0; i < 4; ++i) engage(17, i, FIRE(1), 82, 3);
    rest(248);
    fly_to(2175, 2337, 132, 3, 18, 224);
    rest(246);

    /* Set two timed charges at the tunnel and retreat to the previous floe. */
    fly_to(2084, 2495, 143, 3, 25, 236);
    rest(227);
    hold(FIRE(4), 1);
    rest(93);
    hold(FIRE(4), 1);
    fly_to(2175, 2337, 133, 5, 21, 218);
    rest(185);
    if (!sim->trigger_fire_count[5] || !sim->trigger_fire_count[15] || !sim->units[3].alive)
        fail("rescue or demolition incomplete");
}

static void rag02(void)
{
    /* Cross the broken platforms to the shielded gun. */
    fly_to(361, 346, 1113, 5, 38, 216);
    rest(172);
    engage(3, 0, PRIMARY, 87, 4);
    engage(12, 0, FIRE(3) | OW_SIM_ACT_LOCK, 103, 2);
    fly_to(135, 392, 1048, 4, 19, 256);
    rest(252);
    fly_to(119, 622, 1100, 3, 4, 266);
    rest(181);
    engage(27, 0, PRIMARY, 73, 0);
    for (int i = 0; i < 2; ++i) engage(10, i, FIRE(2), 61, 0);
    fly_to(312, 800, 1101, 3, 15, 266);
    rest(287);
    fly_to(420, 1065, 1097, 5, 4, 262);
    rest(302);
    fly_to(419, 1219, 1129, 3, 4, 232);
    rest(292);
    fly_to(219, 1356, 1012, 4, 6, 249);
    rest(268);

    /* Find health and armor before the ambush. */
    fly_to(98, 1386, 1104, 4, 6, 249);
    rest(83);
    walk(-29, 1402, 1.3, 216, 1);
    walk(-29, 1402, 0.75, 6, 0);
    fly_to(-29, 1402, 1105, 1.6, 36, 174);
    walk(-29, 1402, 1.3, 35, 1);
    walk(-29, 1402, 0.75, 6, 0);
    walk(-18, 1392, 1.3, 56, 1);
    walk(-18, 1392, 0.75, 6, 0);
    engage(20, 0, FIRE(2), 79, 4);
    rest(166);

    /* Fight toward the vertical shaft. */
    fly_to(-186, 1484, 1254, 4, 2, 249);
    rest(83);
    engage(39, 0, PRIMARY, 78, 2);
    for (int i = 0; i < 2; ++i) engage(28, i, FIRE(2), 76, 4);
    rest(51);
    fly_to(-391, 1516, 1256, 4, 5, 249);
    rest(204);
    fly_to(-496, 1524, 1258, 4, 17, 249);
    rest(199);
    fly_to(-556, 1612, 1258, 4, 6, 249);
    rest(285);
    fly_to(-779, 1624, 1306, 4, 3, 249);
    rest(220);

    /* Brake the descent. Drop a timed mine and break for the east wall. */
    fly_to(-866, 1595, 940, 5, 6, 219);
    fly_to(-868, 1626, 925, 5, 1, 160);
    hold(FIRE(5), 1);
    walk(-790, 1570, 1.3, 146, 1);
    walk(-790, 1570, 0.75, 6, 0);
    rest(234);
    walk(-790, 1570, 1.3, 73, 1);
    walk(-790, 1570, 0.75, 6, 0);
    engage(30, 0, FIRE(2), 93, 3);
    engage(36, 0, FIRE(1), 98, 3);
    engage(36, 0, PRIMARY, 96, 3);
    engage(36, 0, FIRE(1), 95, 3);

    /* Recover health. Cover the tunnel entrance with proximity mines. */
    walk(-960, 1634, 1.3, 260, 1);
    walk(-960, 1634, 0.75, 6, 0);
    rest(53);
    walk(-922, 1590, 6, 266, 0);
    walk(-922, 1580, 6, 266, 0);
    hold(FIRE(4), 1);
    walk(-979, 1556, 6, 138, 1);
    hold(FIRE(4), 1);
    for (int i = 0; i < 6; ++i) engage(38, i, PRIMARY, 62, 1);

    /* Follow the tunnel to the generator and destroy it with guided missiles. */
    walk(-1178, 1474, 6, 250, 0);
    walk(-1318, 1411, 6, 250, 0);
    walk(-1445, 1363, 6, 250, 0);
    walk(-1564, 1315, 6, 250, 0);
    fire_at(STRUCTURE, 1, 0, FIRE(3) | OW_SIM_ACT_LOCK, 184, 0, 0, 0, 0);

    /* Retrace the tunnel and climb the platforms, refueling on each landing. */
    walk(-1445, 1363, 6, 333, 0);
    walk(-1318, 1411, 6, 333, 0);
    walk(-1178, 1474, 6, 333, 0);
    walk(-944, 1573, 6, 333, 0);
    walk(-887, 1614, 6, 333, 0);
    rest(53);
    hold(JETS, 104);
    move_to(-859, 1592, 0, 1.4, 0, 85, 1, 0, JETS);
    rest(290);
    hold(JETS, 89);
    fly_to(-884, 1562, 1162, 3, 4, 106);
    rest(303);
    hold(JETS, 118);
    move_to(-888, 1535, 0, 1.4, 0, 85, 1, 0, JETS);
    rest(290);
    walk(-829, 1543, 6, 135, 1);
    walk(-786, 1609, 6, 135, 1);
    walk(-786, 1633, 3, 85, 1);
    rest(43);

    /* Return to the gun and fire the remaining missiles. */
    fly_to(-556, 1612, 1258, 5, 58, 268);
    rest(204);
    fly_to(-496, 1524, 1257, 5, 20, 242);
    rest(202);
    fly_to(-391, 1516, 1257, 5, 20, 242);
    rest(202);
    fly_to(-186, 1484, 1257, 5, 20, 242);
    rest(202);
    fire_at(STRUCTURE, 0, 0, FIRE(3) | OW_SIM_ACT_LOCK, 243, 0, 0, 0, 0);
    if (!sim->trigger_fire_count[0] || !sim->trigger_fire_count[1])
        fail("shaft ambush or generator skipped");
}

static void rag03(void)
{
    /* Let the three strike craft bomb the approach, then engage the flyers. */
    rest(650);
    for (int i = 0; i < 2; ++i) engage(18, i, FIRE(1), 60, 6);
    for (int i = 0; i < 3; ++i) engage(6, i, FIRE(1), 66, 4);
    fly_to(196, -170, 191, 5, 21, 381);
    rest(307);

    /* Get a clear angle on the guards and the defenders on the ship. */
    fly_to(436, 38, 168, 5, 44, 339);
    rest(204);
    fly_to(642, 50, 276, 5, 8, 261);
    rest(282);
    fly_to(701, 141, 210, 5, 69, 180);
    rest(18);
    for (int i = 0; i < 3; ++i) engage(17, i, FIRE(2) | OW_SIM_ACT_LOCK, 60, 0);
    engage(7, 1, FIRE(3), 70, 0);
    engage(7, 2, FIRE(3), 85, 0);
    for (int i = 0; i < 3; ++i) engage(7, i, FIRE(1), 87, 0);
    for (int i = 0; i < 2; ++i) engage(16, i, FIRE(2) | OW_SIM_ACT_LOCK, 92, 0);

    /* Climb the eastern ridge to the health pickup. */
    fly_to(975, 335, 166, 5, 21, 302);
    rest(265);
    fly_to(973, 398, 244, 5, 10, 178);
    rest(220);
    fly_to(940, 552, 341, 2, 13, 206);
    walk(940, 552, 1.3, 92, 1);
    walk(940, 552, 0.75, 6, 0);
    rest(205);
    hold(JETS, 66);
    fly_to(944, 557, 342, 3, 8, 180);
    walk(940, 552, 1.3, 48, 1);
    walk(940, 552, 0.75, 6, 0);
    rest(193);

    /* Engage Guard D and wait out the delayed flyer attack. */
    fly_to(842, 713, 379, 5, 5, 218);
    rest(160);
    fly_to(816, 810, 356, 5, 6, 132);
    for (int i = 0; i < 2; ++i) engage(21, i, FIRE(3), 94, 2);
    for (int i = 0; i < 2; ++i) engage(21, i, FIRE(2) | OW_SIM_ACT_LOCK, 108, 1);
    for (int i = 0; i < 2; ++i) engage(21, i, FIRE(1), 90, 2);
    rest(946);

    /* Cross the ravine. Fire at the patrols between pulse rifle recharges. */
    fly_to(527, 861, 268, 5, 66, 306);
    rest(157);
    fly_to(492, 820, 229, 5, 27, 106);
    for (int i = 0; i < 4; ++i) {
        engage(20, i, PRIMARY, 100, 0);
        rest(97);
    }
    for (int i = 0; i < 3; ++i) {
        engage(5, i, PRIMARY, 133, 2);
        rest(97);
    }
    for (int i = 0; i < 4; ++i) {
        engage(20, i, PRIMARY, 158, 0);
        rest(97);
    }
    for (int i = 0; i < 3; ++i) {
        engage(5, i, PRIMARY, 140, 1);
        rest(97);
    }

    /* Descend to engage Guard A and bring the mission counter to zero. */
    fly_to(420, 836, 167, 5, 42, 120);
    for (int i = 0; i < 3; ++i) engage(15, i, FIRE(1), 128, 0);
    if (!sim->trigger_fire_count[9] || !sim->trigger_fire_count[16] || sim->counters[0])
        fail("late wave or remaining enemy counter");
}

static void rag04(void)
{
    /* Descend to the ventilation duct. Break the intake grate. */
    fly_to(13, 169, 1218, 2, 1, 561);
    engage(4, 0, FIRE(1), 63, 0);
    rest(262);
    fire_at(PLACE, 0, 0, FIRE(1), 32, 0, 13, 207, 1226);
    fly_to(13, 293, 1226, 4, 1, 154);
    rest(222);
    fly_to(13, 330, 1302, 4, 1, 131);
    fly_to(-55, 330, 1301, 4, 1, 98);
    rest(192);

    /* Take the western shaft and break through the service passages. */
    walk(-191, 330, 2, 193, 1);
    fly_to(-191, 330, 1227, 3, 1, 76);
    fly_to(-191, 434, 1227, 2, 1, 148);
    rest(129);
    fire_at(PLACE, 0, 0, FIRE(1), 46, 0, -185, 433, 1220);
    fly_to(-145, 433, 1221, 2.8, 1, 103);
    fly_to(-145, 520, 1221, 2.8, 1, 103);
    fly_to(-191, 522, 1221, 2.8, 1, 103);
    fire_at(PLACE, 0, 0, FIRE(1), 37, 0, -191, 539, 1227);
    rest(231);
    fly_to(-191, 584, 1226, 2, 1, 115);
    rest(78);
    fire_at(PLACE, 0, 0, FIRE(1), 48, 0, -191, 585, 1181);
    fly_to(-191, 585, 1122, 2, 1, 151);
    rest(163);

    /* Cross to the fan and climb down to the captain. */
    fly_to(-113, 581, 1119, 3, 1, 131);
    fly_to(-108, 552, 1007, 4, 1, 112);
    rest(185);
    fly_to(-161, 551, 1007, 4, 1, 89);
    engage(14, 0, FIRE(1), 71, 2);
    rest(145);
    fly_to(-211, 528, 931, 4, 1, 119);
    fly_to(-245, 671, 836, 6, 1, 186);
    fly_to(-229, 696, 808, 3, 1, 71);
    rest(252);
    move_to(-241, 719, 788, 4, 0, 41, 0, 1, 0);
    move_to(-228, 811, 756, 4, 1, 143, 0, 1, 0);
    walk(-203, 859, 6, 105, 1);

    /* Retrieve the key and shoot the fan control. */
    fire_at(PLACE, 0, 0, FIRE(1), 34, 0, -225, 799, 749);
    walk(-228, 811, 3, 49, 1);
    walk(-203, 859, 2, 108, 1);
    hold(JETS, 46);
    fly_to(-228, 846, 776, 2, 1, 102);
    rest(112);
    fly_to(-186, 815, 785, 5, 6, 96);
    fire_at(STRUCTURE, 0, 0, FIRE(3) | OW_SIM_ACT_LOCK, 66, 0, 0, 0, 0);
    rest(283);

    /* Break through the vent. Refuel on the fan before the climb. */
    walk(-228, 810, 3, 137, 1);
    walk(-228, 760, 3, 137, 1);
    fire_at(PLACE, 0, 0, FIRE(1), 31, 0, -228, 760, 750);
    fly_to(-247, 715, 830, 4, 1, 128);
    fly_to(-228, 695, 809, 4, 1, 98);
    rest(296);
    fly_to(-211, 716, 984, 2, 1, 129);
    fly_to(-188, 708, 980, 3, 1, 54);
    rest(289);

    /* Cross the upper duct and descend through the central grating. */
    fly_to(-60, 695, 1009, 3, 2, 187);
    rest(225);
    fly_to(-10, 681, 1017, 3, 1, 94);
    fly_to(3, 676, 1017, 3, 1, 72);
    fly_to(3, 678, 765, 3, 1, 186);
    rest(183);
    walk(2, 427, 4, 335, 1);
    fly_to(3, 418, 575, 3, 1, 156);
    rest(123);
    walk(2, 246, 5, 244, 1);

    /* Enter the lab with the key and retrieve the data. */
    fire_at(PLACE, 0, 0, PRIMARY, 26, 0, 2, 287, 578);
    walk(2, 251, 5, 99, 1);
    fly_to(-139, 165, 316, 4, 1, 277);
    fly_to(-83, 181, 85, 4, 1, 189);
    fly_to(-185, 197, 87, 3, 1, 143);
    fly_to(-192, 241, 87, 4, 1, 64);
    hold(FIRE(5), 1);
    engage(12, 0, FIRE(1), 133, 3);
    engage(12, 0, PRIMARY, 105, 2);
    walk(-192, 430, 2, 239, 1);
    fly_to(-194, 435, 140, 2, 1, 111);
    fly_to(-192, 295, 83, 3, 1, 192);
    rest(260);

    /* Double back and engage the berserker. */
    fly_to(-173, 150, 79, 4, 1, 151);
    engage(9, 0, FIRE(3) | OW_SIM_ACT_LOCK, 420, 3);
    engage(9, 0, FIRE(2), 233, 2);
    if (!sim->doors.has_key[0] || sim->counters[0] != 2 || !sim->trigger_fire_count[5] ||
        !sim->trigger_fire_count[6] || !sim->trigger_fire_count[11] ||
        !sim->trigger_fire_count[15]) fail("rescue, fan or lab data missing");
}

static void rag05(void)
{
    /* Fold the glider and defend the first approach. */
    rest(191);
    hold(OW_SIM_ACT_GLIDER, 1);
    fly_to(340, -214, 158, 5, 3, 430);
    rest(2070);

    /* Engage the defenders on the truck route. Cover both evacuations. */
    walk(-90, -233, 6, 485, 1);
    for (int i = 0; i < 3; ++i) engage(6, i, FIRE(2), 71, 2);
    for (int i = 0; i < 3; ++i) engage(6, i, PRIMARY, 91, 2);
    rest(15220);

    /* Glide east to the second drop zone and draw the last squad into combat. */
    move_to(1202, 295, 0, 6, 0, 139, 0, 0, JETS);
    hold(OW_SIM_ACT_GLIDER, 1);
    rest(404);
    send_controls(0, 0, 227);
    rest(390);
    hold(OW_SIM_ACT_GLIDER, 1);
    fly_to(1007, 430, 310, 5, 36, 335);
    rest(197);
    if (!sim->trigger_fire_count[5] || !sim->trigger_fire_count[6] ||
        !sim->units[1].alive || !sim->units[2].alive || sim->trigger_fire_count[11] ||
        sim->counters[0] < 7) fail("evacuation or SAM defense incomplete");
}

static void rag06(void)
{
    /* Brake both long falls with the jets. Take the eastern route to the engine. */
    walk(12, 186, 4, 124, 1);
    rest(62);
    hold(JETS, 29);
    rest(41);
    fly_to(13, 169, 1219, 4, 1, 232);
    rest(128);
    fire_at(PLACE, 0, 0, FIRE(1), 32, 0, 13, 207, 1226);
    fly_to(13, 295, 1226, 3, 1, 182);
    rest(174);
    fly_to(13, 330, 1226, 3, 1, 134);
    fly_to(109, 330, 1226, 4, 1, 175);
    rest(179);
    fly_to(159, 330, 1145, 3, 1, 165);
    rest(75);
    fly_to(159, 134, 1143, 3, 1, 254);
    rest(64);
    hold(JETS, 27);
    rest(114);

    /* Descend around the core to the demolition point and start the countdown. */
    fly_to(15, 17, 611, 8, 1, 215);
    rest(93);
    fly_to(0, 151, 575, 5, 1, 198);
    rest(99);
    fly_to(0, 54, 612, 6, 1, 178);
    fly_to(0, 159, 576, 5, 1, 151);
    rest(186);

    /* Recharge on the rim before climbing to the central platform. */
    fly_to(0, 145, 747, 3, 1, 104);
    fly_to(0, 101, 749, 4, 2, 57);
    rest(306);
    fly_to(4, 85, 829, 4, 1, 123);
    fly_to(4, 35, 826, 4, 3, 96);
    rest(217);
    fly_to(24, 39, 930, 3, 1, 98);
    fly_to(64, 175, 900, 4, 3, 167);
    rest(215);

    /* Clear the snipers, then fight through the ambush on the east gallery. */
    engage(7, 1, FIRE(3) | OW_SIM_ACT_LOCK, 36, 0);
    engage(7, 2, FIRE(3) | OW_SIM_ACT_LOCK, 31, 0);
    rest(65);
    fly_to(65, 172, 1065, 3, 1, 101);
    fly_to(98, 112, 1059, 4, 3, 83);
    rest(10);
    engage(5, 1, FIRE(3) | OW_SIM_ACT_LOCK, 106, 0);
    walk(29, 42, 6, 57, 1);
    engage(6, 1, FIRE(3) | OW_SIM_ACT_LOCK, 91, 1);
    engage(6, 0, FIRE(2), 62, 3);
    walk(145, 159, 6, 142, 1);
    rest(31);

    /* Return via the eastern vent. */
    fly_to(159, 189, 1149, 3, 1, 109);
    fly_to(159, 297, 1144, 4, 3, 129);
    rest(248);
    fly_to(159, 330, 1238, 3, 1, 126);
    fly_to(67, 330, 1231, 4, 3, 134);
    rest(255);
    fly_to(13, 330, 1228, 3, 1, 118);
    fly_to(13, 210, 1225, 4, 3, 148);
    rest(98);
    fly_to(13, 169, 1221, 3, 1, 87);
    rest(98);

    /* Land beside the retracting hatch to refuel before the last shaft. */
    hold(JETS, 104);
    fly_to(13, 156, 1387, 1.1, 1, 48);
    rest(280);
    fly_to(13, 169, 1461, 3, 1, 91);
    fly_to(30, 185, 1455, 4, 3, 89);
    rest(256);

    /* Clear both ends of the pit and climb to the catwalk. */
    hold(JETS, 69);
    fly_to(94, 160, 1551, 5, 1, 135);
    engage(1, 2, FIRE(3) | OW_SIM_ACT_LOCK, 17, 0);
    engage(1, 1, FIRE(2), 49, 0);
    engage(2, 0, FIRE(3) | OW_SIM_ACT_LOCK, 17, 0);
    engage(2, 1, FIRE(2), 49, 0);
    rest(117);
    hold(JETS, 58);
    fly_to(0, 102, 1746, 2, 1, 107);
    rest(2);
    engage(3, 1, FIRE(1), 86, 2);
    engage(3, 0, FIRE(2), 107, 1);
    engage(3, 1, PRIMARY, 75, 1);
    engage(3, 1, FIRE(1), 69, 1);
    rest(33);

    /* Fire from above the catwalk, then use the sniper ledge to reach the exit. */
    hold(JETS, 81);
    engage(8, 0, FIRE(3) | OW_SIM_ACT_LOCK, 17, 0);
    engage(8, 0, FIRE(2), 34, 0);
    hold(JETS, 21);
    rest(251);
    hold(JETS, 88);
    fly_to(-44, 66, 1824, 2, 2, 113);
    rest(304);
    fly_to(0, 128, 2020, 5, 2, 158);
    if (!sim->trigger_fire_count[0] || !sim->trigger_fire_count[3] ||
        !sim->trigger_fire_count[13] || sim->trigger_fire_count[10] ||
        sim->counters[1] != 11 || sim->countdown_remaining_us <= 0)
        fail("demolition or timed escape incomplete");
}

static void jug01(void)
{
    /* Use the plasma cannon before the lab groups reach the first alarm. */
    for (int i = 0; i < 4; ++i) engage(1, i, FIRE(1), 71, 4);
    for (int i = 0; i < 4; ++i) engage(3, i, FIRE(1), 83, 6);

    /* Resupply at spawn and stop the runners heading for the next alarm. */
    walk(-448, 73, 1.3, 145, 1);
    walk(-448, 73, 0.75, 6, 0);
    for (int i = 0; i < 3; ++i) engage(2, i, FIRE(1), 82, 8);
    for (int i = 0; i < 2; ++i) engage(4, i, FIRE(1), 86, 4);
    walk(-431, 56, 1.3, 145, 1);
    walk(-431, 56, 0.75, 6, 0);
    walk(-443, 8, 1.3, 145, 1);
    walk(-443, 8, 0.75, 6, 0);
    walk(-429, 44, 1.3, 145, 1);
    walk(-429, 44, 0.75, 6, 0);

    /* Take the lab corridor. Engage the fourth group with the pulse rifle. */
    walk(-562, 262, 6, 246, 0);
    walk(-650, 519, 6, 246, 0);
    walk(-730, 526, 6, 246, 0);
    walk(-772, 554, 6, 246, 0);
    walk(-786, 610, 6, 246, 0);
    walk(-786, 764, 6, 192, 0);
    walk(-740, 812, 6, 192, 0);
    rest(212);
    walk(-703, 953, 6, 162, 0);
    walk(-696, 1013, 6, 162, 0);
    walk(-776, 1014, 6, 162, 0);
    for (int i = 0; i < 2; ++i) engage(7, i, PRIMARY, 87, 3);

    /* Drop through the shaft, cross the bridge and clear both catwalks. */
    fly_to(-791, 1212, -289, 5, 24, 204);
    fly_to(-791, 1238, -406, 3, 1, 126);
    rest(86);
    fly_to(-619, 1239, -427, 4, 1, 196);
    rest(33);
    fly_to(-617, 1416, -524, 5, 1, 198);
    fly_to(-484, 1556, -554, 5, 5, 194);
    walk(-381, 1562, 6, 109, 0);
    for (int i = 0; i < 2; ++i) engage(8, i, PRIMARY, 77, 3);
    for (int i = 0; i < 2; ++i) engage(9, i, FIRE(1), 80, 6);

    /* Jet across the gap and stop the final alarm runners. */
    fly_to(-297, 1848, -642, 5, 29, 256);
    for (int i = 0; i < 2; ++i) engage(10, i, PRIMARY, 79, 5);
    walk(-297, 1988, 6, 138, 1);
    rest(174);

    /* Take the western catwalk. Target the escorts and leave the Mastermind alive. */
    fly_to(-336, 2146, -578, 4, 19, 197);
    walk(-335, 2279, 6, 113, 1);
    fly_to(-359, 2449, -653, 5, 7, 184);
    engage(14, 0, FIRE(1), 198, 2);
    engage(13, 0, FIRE(1), 161, 2);
    if (sim->counters[0] != 9 || sim->counters[1] || !sim->units[12].alive ||
        sim->trigger_fire_count[14] || sim->trigger_fire_count[28] ||
        sim->trigger_fire_count[30]) fail("alarm, escape or Mastermind lost");
}

static void jug02(void)
{
    /* Bank toward the engineers and fire rockets at the first pursuing flyers. */
    rest(310);
    send_controls(0, 307, 151);
    rest(136);
    send_controls(JETS, 169, 74);
    hold(JETS, 211);
    send_controls(FIRE(3), -181, 10);
    hold(FIRE(3), 55);
    rest(122);

    /* Glide ahead, then fold the wings and clear the defenders at the crossing. */
    send_controls(0, -65, 0);
    rest(751);
    hold(OW_SIM_ACT_GLIDER, 1);
    for (int i = 0; i < 3; ++i) engage(4, i, FIRE(3), 52, 2);
    rest(131);

    /* Launch again and cover the engineers against both hopper ambushes. */
    move_to(-302, 5450, 0, 6, 0, 139, 0, 0, JETS);
    hold(OW_SIM_ACT_GLIDER, 1);
    rest(454);
    send_controls(0, 0, 226);
    rest(291);
    send_controls(0, 300, 0);
    rest(153);
    hold(OW_SIM_ACT_GLIDER, 1);
    for (int i = 0; i < 2; ++i) engage(10, i, FIRE(3), 55, 3);
    walk(-93, 5578, 6, 284, 1);
    for (int i = 0; i < 2; ++i) engage(9, i, FIRE(3), 47, 3);
    for (int i = 0; i < 2; ++i) engage(9, i, FIRE(1), 77, 2);

    /* Follow the team to the reactor approach. The first arrival ends the mission. */
    move_to(53, 8551, 0, 6, 0, 137, 0, 0, JETS);
    hold(OW_SIM_ACT_GLIDER, 1);
    rest(426);
    send_controls(0, 0, 232);
    rest(1203);
    if (!sim->units[1].alive || !sim->units[12].alive || !sim->units[13].alive ||
        sim->counters[3] || sim->units[4].alive || sim->units[9].alive ||
        sim->units[10].alive || sim->counters[0] < 1)
        fail("engineer lost or support incomplete");
}

static void jug03(void)
{
    /* Pull up into the open passage and fly through to the chamber. */
    rest(417);
    send_controls(JETS, 0, 333);
    hold(JETS, 142);
    rest(219);

    /* Fold the wings over the Queen. Switch rifles as the automatic burst ends. */
    hold(JETS, 306);
    hold(OW_SIM_ACT_GLIDER, 1);
    rest(80);
    engage(1, 0, FIRE(1), 540, 0);
    engage(1, 0, PRIMARY, 242, 0);
    if (sim->units[1].alive || sim->trigger_fire_count[4]) fail("Queen or timer");
}

static void dead01(void)
{
    /* Cross the pit and enter the vent. */
    fly_to(-1473, 169, 14, 5, 1, 401);
    fly_to(-1227, 169, 13, 3, 1, 261);
    walk(-1226, 169, 1.3, 145, 1);
    walk(-1226, 169, 0.75, 6, 0);

    /* Open the panel and climb into the upper duct. */
    fire_at(PLACE, 0, 0, FIRE(1), 34, 0, -1226, 207, 13);
    walk(-1226, 331, 1.3, 239, 1);
    walk(-1226, 331, 0.75, 6, 0);
    walk(-1238, 330, 1.3, 69, 1);
    walk(-1238, 330, 0.75, 6, 0);
    rest(25);
    hold(JETS, 132);
    fly_to(-1144, 330, 159, 3, 1, 203);
    walk(-1143, 330, 1.3, 69, 1);
    walk(-1143, 330, 0.75, 6, 0);
    rest(19);

    /* Engage the first squad from above, then drop into the hold. */
    walk(-1144, 130, 6, 310, 0);
    engage(1, 0, FIRE(2) | OW_SIM_ACT_LOCK, 108, 0);
    engage(1, 1, FIRE(2) | OW_SIM_ACT_LOCK, 60, 0);
    fly_to(-1035, 5, 79, 5, 7, 172);
    engage(1, 2, FIRE(3), 98, 0);
    fly_to(-986, 73, -35, 5, 2, 135);
    rest(28);

    /* Leave a remote charge and detonate it after backing away. */
    hold(FIRE(4), 1);
    hold(0, 49);
    hold(FIRE(4), 1);
    rest(22);
    engage(2, 2, FIRE(2) | OW_SIM_ACT_LOCK, 9, 1);
    engage(2, 2, FIRE(1), 73, 2);

    /* Fire on the fourth group. Trap the returning patrol with a second charge. */
    fire_at(MEMBER, 4, 0, FIRE(3), 88, 0, 0, 0, 12);
    engage(4, 0, PRIMARY, 60, 0);
    hold(FIRE(4), 1);
    rest(106);
    walk(-1098, 115, 0.1, 69, 0);
    hold(FIRE(4), 1);
    rest(7);

    /* Cross to the Shredders and switch to flechettes. */
    walk(-921, 104, 1.3, 244, 1);
    walk(-921, 104, 0.75, 6, 0);
    fly_to(-865, 12, -38, 5, 3, 198);
    walk(-849, -68, 6, 83, 0);
    engage(3, 1, FIRE(2) | OW_SIM_ACT_LOCK, 12, 0);
    engage(3, 0, FIRE(1), 60, 4);
    engage(3, 1, FIRE(1), 60, 2);
    if (sim->counters[0] != 4 || !sim->structures.slots[0].active ||
        sim->structures.slots[0].hp <= 0 || sim->trigger_fire_count[10])
        fail("missing invaders or engine breached");
}

static void dead02(void)
{
    /* The exit rejects us without the dampener. Take the rear shaft. */
    walk(0, 308, 5, 403, 0);
    walk(0, -151, 5, 403, 0);
    walk(45, -254, 5, 403, 0);
    walk(0, -301, 5, 403, 0);
    rest(206);
    walk(16, -245, 5, 240, 0);
    walk(47, -198, 5, 240, 0);
    walk(7, -123, 5, 240, 0);
    walk(0, 30, 5, 240, 0);
    rest(90);

    /* Drop beside the elevator and collect the dampener. */
    walk(0, 180, 1.3, 147, 1);
    walk(0, 180, 0.75, 6, 0);
    fly_to(0, 166, -824, 5, 1, 156);
    walk(0, 19, 1.3, 172, 1);
    walk(0, 19, 0.75, 6, 0);
    rest(45);

    /* Climb three decks. Reverse thrust and recharge on each landing. */
    for (int deck = -650; deck <= -300; deck += 175) {
        walk(0, 186, 6, 178, 0);
        hold(JETS, 27);
        send_controls(JETS, 1024, 0);
        hold(JETS, 53);
        fly_to(0, 147, deck, 3, 1, 127);
        rest(315);
    }

    /* Leave the elevator and climb through the open shaft. */
    walk(0, 45, 6, 70, 0);
    hold(JETS, 89);
    fly_to(0, -20, -193, 3, 1, 111);
    rest(112);
    fly_to(0, -268, -190, 5, 1, 248);
    rest(314);

    /* Climb to the surface and fly over the ambush to the exit. */
    walk(0, -287, 6, 271, 0);
    hold(JETS, 19);
    send_controls(JETS, 1024, 0);
    hold(JETS, 64);
    fly_to(0, -264, -21, 3, 1, 144);
    walk(45, -218, 5, 193, 0);
    walk(45, -139, 5, 193, 0);
    walk(0, -77, 5, 193, 0);
    walk(0, -18, 5, 193, 0);
    fly_to(0, 310, 37, 5, 14, 285);
    if (!sim->trigger_fire_count[5] || !sim->trigger_fire_count[4] ||
        sim->counters[0] != 11 || sim->counters[1] != 10)
        fail("early exit, dampener or return path");
}

static void dead03(void)
{
    /* Start with the wings already open. Fold them above the south sink. */
    rest(1590);
    hold(OW_SIM_ACT_GLIDER, 1);
    fly_to(141, -1020, 26, 5, 6, 403);
    fire_at(STRUCTURE, 1, 0, PRIMARY, 177, 0, 0, 0, 0);

    /* Glide under the spoke. Follow the wall for a shot at the eastern sink. */
    walk(350, -980, 6, 222, 0);
    move_to(1180, -436, 0, 6, 0, 27, 0, 0, JETS);
    hold(OW_SIM_ACT_GLIDER, 1);
    send_controls(JETS, 0, 317);
    hold(JETS, 189);
    send_controls(0, 0, -267);
    hold(0, 91);
    hold(OW_SIM_ACT_GLIDER, 1);
    fly_to(1123, -554, 237, 5, 8, 198);
    walk(789, -664, 5, 170, 0);
    walk(769, -599, 5, 170, 0);
    walk(791, -510, 5, 170, 0);
    walk(818, -443, 5, 170, 0);
    walk(972, -402, 5, 170, 0);
    walk(1041, -388, 5, 135, 0);
    walk(1111, -414, 5, 135, 0);
    walk(1114, -470, 6, 120, 0);
    fire_at(STRUCTURE, 4, 0, PRIMARY, 116, 0, 0, 0, 32);

    /* Reach the northern island and fire from the ridge. */
    walk(1106, -414, 5, 245, 0);
    walk(1050, -391, 5, 245, 0);
    walk(812, -413, 5, 245, 0);
    walk(816, -330, 5, 245, 0);
    walk(943, 189, 6, 607, 0);
    move_to(860, 505, 0, 6, 0, 23, 0, 0, JETS);
    hold(OW_SIM_ACT_GLIDER, 1);
    send_controls(JETS, 0, 47);
    hold(JETS, 75);
    rest(31);
    hold(OW_SIM_ACT_GLIDER, 1);
    fly_to(848, 498, 260, 3, 1, 182);
    walk(785, 659, 6, 190, 0);
    fire_at(STRUCTURE, 2, 0, PRIMARY, 108, 0, 0, 0, 54);

    /* Stay ahead of the pursuit and cross to the northwest. */
    move_to(114, 1094, 0, 6, 0, 30, 0, 0, JETS);
    hold(OW_SIM_ACT_GLIDER, 1);
    send_controls(JETS, 0, 57);
    hold(JETS, 74);
    send_controls(0, 0, -130);
    hold(0, 168);
    hold(OW_SIM_ACT_GLIDER, 1);
    fly_to(82, 1060, 216, 5, 22, 176);
    rest(266);
    move_to(-559, 785, 0, 6, 0, 27, 0, 0, JETS);
    hold(OW_SIM_ACT_GLIDER, 1);
    send_controls(JETS, 0, -146);
    hold(JETS, 104);
    rest(85);
    hold(OW_SIM_ACT_GLIDER, 1);
    fly_to(-545, 793, 43, 5, 7, 280);
    fire_at(STRUCTURE, 0, 0, PRIMARY, 107, 0, 0, 0, 41);
    rest(203);

    /* Climb to the last island and skirt the barrier. */
    move_to(-1039, 128, 0, 6, 0, 23, 0, 0, JETS);
    hold(OW_SIM_ACT_GLIDER, 1);
    send_controls(JETS, 0, 321);
    hold(JETS, 212);
    send_controls(0, 0, -334);
    hold(0, 110);
    hold(OW_SIM_ACT_GLIDER, 1);
    fly_to(-997, 147, 239, 5, 9, 216);
    rest(23);
    walk(-939, -214, 5, 380, 0);
    walk(-796, -381, 5, 380, 0);
    walk(-751, -434, 5, 380, 0);
    walk(-713, -508, 5, 380, 0);
    walk(-692, -615, 5, 380, 0);
    walk(-739, -655, 5, 380, 0);
    fire_at(STRUCTURE, 3, 0, PRIMARY, 111, 0, 0, 0, 35);

    /* Double back for an unobstructed run at the cannon. */
    walk(-688, -609, 5, 291, 0);
    walk(-720, -478, 5, 291, 0);
    walk(-775, -408, 5, 291, 0);
    walk(-979, -311, 5, 291, 0);
    walk(-1247, -203, 5, 291, 0);
    rest(39);

    /* Pull up steeply. Pulse the jets to crest the vent, then level out. */
    move_to(0, 14, 0, 6, 0, 18, 0, 0, JETS);
    hold(OW_SIM_ACT_GLIDER, 1);
    send_controls(JETS, 0, 853);
    hold(JETS, 127);
    for (int pulse = 0; pulse < 53; ++pulse) {
        hold(JETS, 5);
        rest(12);
    }
    send_controls(JETS, 0, -898);
    hold(JETS, 64);
    rest(442);
    if (sim->counters[0] != 0 || sim->trigger_fire_count[1] != 5 ||
        !sim->trigger_fire_count[3] || !sim->trigger_fire_count[8])
        fail("heat sinks or vent approach");
}

static void dead04(void)
{
    /* Fire between jet bursts. Break two panels on each level before descending. */
    fly_to(-147, -275, 5641, 3, 1, 223);
    fire_at(STRUCTURE, 31, 0, FIRE(1), 12, 0, 0, 0, 0);
    hold(JETS, 23);
    fire_at(STRUCTURE, 32, 0, FIRE(1), 16, 0, -4, 0, 0);
    hold(JETS, 19);
    hold(OW_SIM_ACT_STRAFE_RIGHT | OW_SIM_ACT_BACK, 71);
    rest(246);

    /* Cross the gap, brake above the second field and land on the lower rim. */
    walk(-121, -229, 6, 73, 0);
    rest(96);
    fly_to(-121, -229, 4627, 3, 1, 189);
    fire_at(STRUCTURE, 26, 0, FIRE(1), 12, 0, 0, 0, 0);
    hold(JETS, 24);
    fire_at(STRUCTURE, 27, 0, FIRE(1), 16, 0, -4, 0, 0);
    hold(JETS, 19);
    hold(OW_SIM_ACT_STRAFE_RIGHT | OW_SIM_ACT_FORWARD, 128);
    rest(43);
    hold(JETS, 41);
    rest(281);

    /* Use the third and fourth pairs of panels facing the same way. */
    fly_to(-146, -238, 3605, 3, 1, 235);
    fire_at(STRUCTURE, 21, 0, FIRE(1), 12, 0, 0, 0, 0);
    hold(JETS, 24);
    fire_at(STRUCTURE, 22, 0, FIRE(1), 16, 0, -4, 0, 0);
    hold(JETS, 19);
    hold(OW_SIM_ACT_STRAFE_LEFT | OW_SIM_ACT_BACK, 110);
    rest(51);
    hold(JETS, 40);
    rest(264);
    fly_to(-146, -238, 2582, 3, 1, 256);
    fire_at(STRUCTURE, 16, 0, FIRE(1), 12, 0, 0, 0, 0);
    hold(JETS, 24);
    fire_at(STRUCTURE, 17, 0, FIRE(1), 16, 0, -4, 0, 0);
    hold(JETS, 19);
    hold(OW_SIM_ACT_STRAFE_RIGHT | OW_SIM_ACT_BACK, 102);
    rest(62);
    hold(JETS, 29);
    rest(121);

    /* Hop across the lip to the health pickup. Save four shots for the last two fields. */
    fly_to(-18, -372, 1799, 2, 3, 120);
    rest(120);
    fly_to(-146, -238, 1560, 3, 1, 235);
    fire_at(STRUCTURE, 11, 0, FIRE(1), 12, 0, 0, 0, 0);
    hold(JETS, 24);
    fire_at(STRUCTURE, 12, 0, FIRE(1), 16, 0, -4, 0, 0);
    hold(JETS, 19);
    hold(OW_SIM_ACT_STRAFE_LEFT | OW_SIM_ACT_BACK, 105);
    rest(42);
    hold(JETS, 35);
    rest(231);
    fly_to(-146, -238, 537, 3, 1, 256);
    fire_at(STRUCTURE, 6, 0, FIRE(1), 12, 0, 0, 0, 0);
    hold(JETS, 24);
    fire_at(STRUCTURE, 7, 0, FIRE(1), 16, 0, 0, 0, 0);
    hold(JETS, 19);

    /* Drop to the ring and reverse on the way down to the console deck. */
    hold(OW_SIM_ACT_STRAFE_RIGHT, 93);
    rest(339);
    walk(0, 0, 6, 116, 0);
    hold(OW_SIM_ACT_BACK, 31);
    fly_to(-721, -221, -1516, 4, 1, 493);

    /* Collect ammunition, armor and health before approaching the console. */
    walk(-699, -221, 1.3, 145, 1);
    walk(-699, -221, 0.75, 6, 0);
    walk(-827, -532, 6, 406, 0);
    walk(-827, -532, 1.3, 145, 1);
    walk(-827, -532, 0.75, 6, 0);
    walk(-768, -1014, 6, 567, 0);
    walk(-768, -1014, 1.3, 145, 1);
    walk(-768, -1014, 0.75, 6, 0);

    /* Approach from the side to arm the bomb, then face the inner shaft. */
    walk(-734, -833, 3, 248, 0);
    walk(-650, -886, 3, 248, 0);
    walk(-360, -768, 6, 419, 0);
    rest(131);

    /* Lead the rail car with plasma and strafe left on the first pass. */
    engage(2, 0, FIRE(1), 144, 31);
    engage(2, 0, FIRE(1) | OW_SIM_ACT_STRAFE_LEFT, 285, 40);

    /* Catch the next pass with swarms and rockets before the car gets away. */
    walk(-41, -775, 6, 559, 0);
    rest(746);
    engage(2, 0, FIRE(2) | OW_SIM_ACT_LOCK, 115, 0);
    engage(2, 0, FIRE(3) | OW_SIM_ACT_STRAFE_LEFT, 212, 58);
    engage(2, 0, FIRE(2) | OW_SIM_ACT_LOCK, 195, 0);
    for (int field = 0; field < 6; ++field) {
        if (sim->trigger_fire_count[9 + field] != 2 || !sim->trigger_fire_count[3 + field])
            fail("field still up or panel pair missed");
    }
    if (!sim->trigger_fire_count[0] || sim->countdown_remaining_us <= 0 ||
        !sim->trigger_fire_count[18] || sim->units[2].alive)
        fail("charge or rail car");
}

static void ia01(void)
{
    /* Single Mission exercise. Use the platforms to reach the mine refill. */
    fly_to(-220, -740, 103, 5, 36, 202);
    rest(215);
    fly_to(-217, -605, 155, 5, 34, 214);
    rest(209);
    fly_to(-125, -425, 146, 5, 48, 229);
    rest(218);
    walk(302, -471, 6, 485, 0);
    fly_to(438, -490, 123, 5, 35, 222);
    rest(232);
    fly_to(591, -550, 104, 5, 34, 212);
    rest(232);
    fly_to(692, -440, 103, 2, 36, 194);
    rest(200);
    walk(692, -440, 1.3, 145, 1);
    walk(692, -440, 0.75, 6, 0);

    /* Cross back to the first silo, set a timed charge and leave the blast area. */
    fly_to(448, -492, 124, 5, 40, 265);
    rest(266);
    fly_to(261, -382, 152, 5, 58, 260);
    rest(244);
    walk(61, -16, 6, 494, 0);
    fly_to(38, 26, 222, 3, 62, 161);
    rest(29);
    hold(FIRE(4), 1);
    walk(-135, -57, 6, 226, 0);
    rest(101);

    /* Use the crest to fire down on the SAM launcher. */
    walk(-116, 162, 6, 218, 0);
    walk(-180, 222, 3, 129, 0);
    fire_at(MEMBER, 4, 0, FIRE(1), 151, 0, 0, 0, 1);

    /* Turn on the pursuing squad, then cross to the last silo and plant the second charge. */
    walk(-114, 173, 5, 145, 0);
    walk(-124, 86, 5, 145, 0);
    engage(0, 0, FIRE(2), 91, 8);
    for (int i = 0; i < 3; ++i) engage(0, i, FIRE(1), 74, 5);
    fly_to(-282, -70, 185, 4, 54, 250);
    rest(33);
    hold(FIRE(4), 1);
    walk(-170, 12, 6, 182, 0);
    rest(201);
    if (!sim->trigger_fire_count[1] || sim->trigger_fire_count[2] != 2 ||
        !sim->trigger_fire_count[5] || sim->counters[0] != 2 || sim->counters[1])
        fail("mine exercise or SAM launcher");
}

static const route routes[] = {
    {"mik01", 0, 33, mik01},
    {"oasis1", 21, 33, oasis1},
    {"oasis2", 8, 33, oasis2},
    {"oasis3", 6, 33, oasis3},
    {"oasis4", 5, 33, oasis4},
    {"oasis5", 32, 33, oasis5},
    {"oasis6", 15, 33, oasis6},
    {"oasis7", 5, 33, oasis7},
    {"anub01", 5, 33, anub01},
    {"anub02", 0, 33, anub02},
    {"anub03", 12, 33, anub03},
    {"anub04", 29, 33, anub04},
    {"anub05", 1, 33, anub05},
    {"rag01", 14, 33, rag01},
    {"rag02", 2, 33, rag02},
    {"rag03", 25, 33, rag03},
    {"rag04", 7, 40, rag04},
    {"rag05", 20, 33, rag05},
    {"rag06", 14, 40, rag06},
    {"jug01", 20, 33, jug01},
    {"jug02", 14, 33, jug02},
    {"jug03", 1, 33, jug03},
    {"dead01", 8, 33, dead01},
    {"dead02", 7, 33, dead02},
    {"dead03", 7, 33, dead03},
    {"dead04", 2, 33, dead04},
    {"ia01", 7, 33, ia01}
};
