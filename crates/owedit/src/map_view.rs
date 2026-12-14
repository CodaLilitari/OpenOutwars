use egui::{Color32, Pos2, Rect, Sense, Stroke, StrokeKind, Vec2};
use owedit_core::{MissionOp, SpatialChangeKind, mission_world_bounds};

use crate::state::{EditorTool, OwEditApp, SelectedEntity};

pub fn show_map_canvas(app: &mut OwEditApp, ui: &mut egui::Ui) {
    let available = ui.available_size();
    let (rect, response) = ui.allocate_exact_size(
        Vec2::new(available.x.max(200.0), available.y.max(200.0)),
        Sense::click_and_drag(),
    );
    app.last_map_rect = Some(rect);

    let painter = ui.painter_at(rect);
    painter.rect_filled(rect, 0.0, Color32::from_rgb(14, 19, 28));

    let diff_ref = app.pending_patch.as_ref().map(|p| &p.report.diff);
    let display_mission = app
        .pending_patch
        .as_ref()
        .map(|p| &p.preview_mission)
        .unwrap_or(&app.mission);
    let bounds = mission_world_bounds(display_mission, diff_ref);

    let base_span = ((bounds.max_x - bounds.min_x).max(bounds.max_y - bounds.min_y)).max(400) as f32;
    let base_scale = (rect.width().min(rect.height()) - 48.0).max(64.0) / base_span;
    let scale = (base_scale * app.zoom).max(0.001);
    let center_screen = rect.center();
    let pan = app.pan_world;

    let world_to_screen = |wx: i32, wy: i32| -> Pos2 {
        let sx = center_screen.x + (wx as f32 - pan[0]) * scale;
        let sy = center_screen.y - (wy as f32 - pan[1]) * scale;
        Pos2::new(sx, sy)
    };
    let screen_to_world = |pos: Pos2| -> [i32; 2] {
        let wx = pan[0] + (pos.x - center_screen.x) / scale;
        let wy = pan[1] - (pos.y - center_screen.y) / scale;
        [wx.round() as i32, wy.round() as i32]
    };

    // Scroll wheel zoom
    if response.hovered() {
        let scroll = ui.input(|i| i.smooth_scroll_delta.y);
        if scroll.abs() > 0.1 {
            let factor = if scroll > 0.0 { 1.15 } else { 1.0 / 1.15 };
            app.zoom = (app.zoom * factor).clamp(0.15, 25.0);
        }
    }

    // Middle or secondary mouse drag pans camera
    if response.dragged_by(egui::PointerButton::Secondary)
        || response.dragged_by(egui::PointerButton::Middle)
    {
        let delta = response.drag_delta();
        app.pan_world[0] -= delta.x / scale;
        app.pan_world[1] += delta.y / scale;
    }

    // Grid lines
    let grid_step = ((base_span / (8.0 * app.zoom)) / 100.0).ceil().max(1.0) as i32 * 100;
    let [vis_min_x, vis_max_y] = screen_to_world(rect.left_top());
    let [vis_max_x, vis_min_y] = screen_to_world(rect.right_bottom());
    let grid_stroke = Stroke::new(1.0, Color32::from_rgb(28, 38, 54));

    let mut gx = (vis_min_x / grid_step - 1) * grid_step;
    while gx <= vis_max_x + grid_step {
        let x = world_to_screen(gx, 0).x;
        if x >= rect.left() && x <= rect.right() {
            painter.line_segment([Pos2::new(x, rect.top()), Pos2::new(x, rect.bottom())], grid_stroke);
        }
        gx += grid_step;
    }
    let mut gy = (vis_min_y / grid_step - 1) * grid_step;
    while gy <= vis_max_y + grid_step {
        let y = world_to_screen(0, gy).y;
        if y >= rect.top() && y <= rect.bottom() {
            painter.line_segment([Pos2::new(rect.left(), y), Pos2::new(rect.right(), y)], grid_stroke);
        }
        gy += grid_step;
    }

    // Patrol routes
    let route_stroke = Stroke::new(1.5, Color32::from_rgba_unmultiplied(42, 140, 175, 190));
    for u in &display_mission.body.units {
        for o in &u.orders {
            if let Some(route) = o.route() {
                for pair in route.windows(2) {
                    if let (Some(a), Some(b)) = (
                        display_mission.body.nav_points.get(pair[0] as usize),
                        display_mission.body.nav_points.get(pair[1] as usize),
                    ) {
                        painter.line_segment(
                            [
                                world_to_screen(a.pos[0], a.pos[1]),
                                world_to_screen(b.pos[0], b.pos[1]),
                            ],
                            route_stroke,
                        );
                    }
                }
            }
        }
    }

    // Nav points (cyan crosses)
    for (idx, nav) in display_mission.body.nav_points.iter().enumerate() {
        let p = world_to_screen(nav.pos[0], nav.pos[1]);
        let col = Color32::from_rgb(76, 212, 240);
        painter.line_segment([p - Vec2::new(5.0, 0.0), p + Vec2::new(5.0, 0.0)], Stroke::new(1.5, col));
        painter.line_segment([p - Vec2::new(0.0, 5.0), p + Vec2::new(0.0, 5.0)], Stroke::new(1.5, col));
        if app.selected == Some(SelectedEntity::NavPoint(idx)) {
            painter.circle_stroke(p, 10.0, Stroke::new(2.0, Color32::WHITE));
        }
    }

    // Models/objects (squares)
    for (idx, obj) in display_mission.body.objects.iter().enumerate() {
        let p = world_to_screen(obj.pos[0], obj.pos[1]);
        let col = match obj.object_type {
            0x0AFA => Color32::from_rgb(80, 145, 255), // flag_blue
            0x0AFB => Color32::from_rgb(245, 80, 80),  // flag_red
            0x0AF2 => Color32::from_rgb(245, 220, 60), // cyball
            _ => Color32::from_rgb(240, 168, 56),
        };
        let r = Rect::from_center_size(p, Vec2::splat(9.0));
        painter.rect_filled(r, 1.0, col);
        if app.selected == Some(SelectedEntity::Model(idx)) {
            painter.rect_stroke(r.expand(4.0), 2.0, Stroke::new(2.0, Color32::WHITE), StrokeKind::Outside);
        }
    }

    // Pickups (green diamonds)
    for (idx, pk) in display_mission.body.pickups.iter().enumerate() {
        let p = world_to_screen(pk.pos[0], pk.pos[1]);
        let pts = vec![
            p + Vec2::new(0.0, -5.0),
            p + Vec2::new(5.0, 0.0),
            p + Vec2::new(0.0, 5.0),
            p + Vec2::new(-5.0, 0.0),
        ];
        painter.add(egui::Shape::convex_polygon(
            pts,
            Color32::from_rgb(64, 230, 112),
            Stroke::NONE,
        ));
        if app.selected == Some(SelectedEntity::Pickup(idx)) {
            painter.circle_stroke(p, 9.0, Stroke::new(2.0, Color32::WHITE));
        }
    }

    // Units (side-colored dots + heading tick + player ring)
    for (idx, u) in display_mission.body.units.iter().enumerate() {
        let p = world_to_screen(u.pos[0], u.pos[1]);
        let col = match u.side {
            0 => Color32::from_rgb(74, 168, 255),
            1 => Color32::from_rgb(240, 76, 76),
            _ => Color32::from_rgb(240, 210, 82),
        };
        painter.circle_filled(p, 5.0, col);
        if (u.flags & 0x20) != 0 {
            painter.circle_stroke(p, 8.0, Stroke::new(1.5, Color32::WHITE));
        }
        let rad = (u.angles[0] as f32).to_radians();
        let head = p + Vec2::new(rad.sin() * 11.0, -rad.cos() * 11.0);
        painter.line_segment([p, head], Stroke::new(1.5, Color32::from_rgb(225, 232, 244)));
        if app.selected == Some(SelectedEntity::Unit(idx)) {
            painter.circle_stroke(p, 11.0, Stroke::new(2.0, Color32::YELLOW));
        }
    }

    // Before-and-after agent patch review overlay
    if let Some(ref pending) = app.pending_patch {
        for sc in &pending.report.diff.spatial_changes {
            match sc.change {
                SpatialChangeKind::Added => {
                    if let Some(ap) = sc.after_pos {
                        let p = world_to_screen(ap[0], ap[1]);
                        painter.circle_stroke(p, 12.0, Stroke::new(2.5, Color32::from_rgb(72, 255, 130)));
                    }
                }
                SpatialChangeKind::Removed => {
                    if let Some(bp) = sc.before_pos {
                        let p = world_to_screen(bp[0], bp[1]);
                        let s = Stroke::new(2.5, Color32::from_rgb(255, 80, 80));
                        painter.circle_stroke(p, 11.0, s);
                        painter.line_segment([p - Vec2::splat(7.0), p + Vec2::splat(7.0)], s);
                        painter.line_segment([p + Vec2::new(-7.0, 7.0), p + Vec2::new(7.0, -7.0)], s);
                    }
                }
                SpatialChangeKind::Moved => {
                    if let (Some(bp), Some(ap)) = (sc.before_pos, sc.after_pos) {
                        let p0 = world_to_screen(bp[0], bp[1]);
                        let p1 = world_to_screen(ap[0], ap[1]);
                        painter.circle_stroke(p0, 9.0, Stroke::new(2.0, Color32::from_rgb(255, 180, 60)));
                        painter.line_segment([p0, p1], Stroke::new(2.5, Color32::from_rgb(255, 225, 70)));
                        painter.circle_stroke(p1, 12.0, Stroke::new(2.5, Color32::from_rgb(72, 255, 130)));
                    }
                }
                SpatialChangeKind::Modified => {
                    if let Some(ap) = sc.after_pos {
                        let p = world_to_screen(ap[0], ap[1]);
                        painter.circle_stroke(p, 12.0, Stroke::new(2.0, Color32::from_rgb(255, 210, 70)));
                    }
                }
            }
        }

        // Overlay banner inside top-left of canvas
        let banner_rect = Rect::from_min_size(rect.left_top() + Vec2::new(10.0, 10.0), Vec2::new(330.0, 26.0));
        painter.rect_filled(banner_rect, 4.0, Color32::from_rgba_unmultiplied(30, 54, 38, 220));
        painter.text(
            banner_rect.left_center() + Vec2::new(8.0, 0.0),
            egui::Align2::LEFT_CENTER,
            format!(
                "PATCH REVIEW OVERLAY: {} change(s) [green=add, red=del, yellow=move]",
                pending.report.diff.total_changes
            ),
            egui::FontId::proportional(11.5),
            Color32::from_rgb(160, 255, 180),
        );
    }

    // Handle left-click tool actions on the canvas (disabled while reviewing a patch so user accepts/rejects cleanly)
    if app.pending_patch.is_none() {
        if response.clicked_by(egui::PointerButton::Primary)
            && let Some(pos) = response.interact_pointer_pos()
        {
            let [wx, wy] = screen_to_world(pos);
            match app.tool {
                EditorTool::Select => {
                    app.selected = pick_nearest_entity(app, pos, &world_to_screen);
                }
                EditorTool::PlaceNavPoint => {
                    let n = app.mission.body.nav_points.len();
                    let label = format!("{}_{n}", app.nav_draft_label.trim());
                    let op = MissionOp::PlaceNavPoint {
                        label,
                        pos: [wx, wy, 0],
                        acceptance_radius: 15,
                        deviation_radius: 30,
                        flags: 0,
                    };
                    if let Err(e) = app.apply_op(op) {
                        app.set_status(e, true);
                    } else {
                        app.selected = Some(SelectedEntity::NavPoint(app.mission.body.nav_points.len() - 1));
                    }
                }
                EditorTool::PlaceModel => {
                    let n = app.mission.body.objects.len();
                    let op = MissionOp::PlaceModel {
                        label: format!("{}_{n}", app.model_draft.label.trim()),
                        model: app.model_draft.model.clone(),
                        object_type: app.model_draft.object_type,
                        pos: [wx, wy, 0],
                        angles: [0, 0, 0],
                        auto_include: true,
                    };
                    if let Err(e) = app.apply_op(op) {
                        app.set_status(e, true);
                    } else {
                        app.selected = Some(SelectedEntity::Model(app.mission.body.objects.len() - 1));
                    }
                }
                EditorTool::PlaceUnit => {
                    let n = app.mission.body.units.len();
                    let op = MissionOp::PlaceUnit {
                        name: format!("{}_{n}", app.unit_draft.name.trim()),
                        size: 1,
                        formation: 5,
                        unit_file: app.unit_draft.unit_file.clone(),
                        unit_type: app.unit_draft.unit_type,
                        side: app.unit_draft.side,
                        pos: [wx, wy, 0],
                        angles: [0, 0, 0],
                        ammunition_type: 0,
                        flags: 0x01,
                        orders: vec![],
                        auto_include: true,
                    };
                    if let Err(e) = app.apply_op(op) {
                        app.set_status(e, true);
                    } else {
                        app.selected = Some(SelectedEntity::Unit(app.mission.body.units.len() - 1));
                    }
                }
                EditorTool::PlacePickup => {
                    let op = MissionOp::PlacePickup {
                        item: app.pickup_draft_item,
                        visible_range: 1000,
                        collision_range: 25,
                        pos: [wx, wy, 0],
                    };
                    if let Err(e) = app.apply_op(op) {
                        app.set_status(e, true);
                    } else {
                        app.selected = Some(SelectedEntity::Pickup(app.mission.body.pickups.len() - 1));
                    }
                }
            }
        }

        // Select tool drag-to-move
        if app.tool == EditorTool::Select {
            if response.drag_started_by(egui::PointerButton::Primary)
                && let Some(pos) = response.interact_pointer_pos()
            {
                let hit = pick_nearest_entity(app, pos, &world_to_screen);
                app.selected = hit;
                app.dragging_entity = hit;
            }
            if response.drag_stopped_by(egui::PointerButton::Primary)
                && let (Some(ent), Some(pos)) = (app.dragging_entity.take(), response.interact_pointer_pos())
            {
                let [wx, wy] = screen_to_world(pos);
                let op = match ent {
                    SelectedEntity::Unit(i) => app.mission.body.units.get(i).map(|u| MissionOp::MoveUnit {
                        index: i,
                        pos: [wx, wy, u.pos[2]],
                        angles: None,
                    }),
                    SelectedEntity::Model(i) => app.mission.body.objects.get(i).map(|o| MissionOp::MoveModel {
                        index: i,
                        pos: [wx, wy, o.pos[2]],
                        angles: None,
                    }),
                    SelectedEntity::Pickup(i) => app.mission.body.pickups.get(i).map(|p| MissionOp::MovePickup {
                        index: i,
                        pos: [wx, wy, p.pos[2]],
                        visible_range: None,
                        collision_range: None,
                    }),
                    SelectedEntity::NavPoint(i) => {
                        app.mission.body.nav_points.get(i).map(|n| MissionOp::MoveNavPoint {
                            index: i,
                            pos: [wx, wy, n.pos[2]],
                            acceptance_radius: None,
                            deviation_radius: None,
                            flags: None,
                        })
                    }
                };
                if let Some(op) = op
                    && let Err(e) = app.apply_op(op)
                {
                    app.set_status(e, true);
                }
            }
        }
    }
}

fn pick_nearest_entity(
    app: &OwEditApp,
    pos: Pos2,
    world_to_screen: &impl Fn(i32, i32) -> Pos2,
) -> Option<SelectedEntity> {
    let mut best: Option<(f32, SelectedEntity)> = None;
    let threshold = 16.0f32;

    let mut check = |d: f32, ent: SelectedEntity| {
        if d <= threshold && best.is_none_or(|(bd, _)| d < bd) {
            best = Some((d, ent));
        }
    };

    for (i, u) in app.mission.body.units.iter().enumerate() {
        check(world_to_screen(u.pos[0], u.pos[1]).distance(pos), SelectedEntity::Unit(i));
    }
    for (i, o) in app.mission.body.objects.iter().enumerate() {
        check(world_to_screen(o.pos[0], o.pos[1]).distance(pos), SelectedEntity::Model(i));
    }
    for (i, pk) in app.mission.body.pickups.iter().enumerate() {
        check(world_to_screen(pk.pos[0], pk.pos[1]).distance(pos), SelectedEntity::Pickup(i));
    }
    for (i, n) in app.mission.body.nav_points.iter().enumerate() {
        check(world_to_screen(n.pos[0], n.pos[1]).distance(pos), SelectedEntity::NavPoint(i));
    }
    best.map(|(_, e)| e)
}
