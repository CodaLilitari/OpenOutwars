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

static const route routes[] = {
    {"mik01", 0, mik01},
    {"oasis1", 21, oasis1},
    {"oasis2", 8, oasis2},
    {"oasis3", 6, oasis3},
    {"oasis4", 5, oasis4},
    {"oasis5", 32, oasis5},
    {"oasis6", 15, oasis6},
    {"oasis7", 5, oasis7}
};
