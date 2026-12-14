use owformats::{Mission, encode_rgba_png};
use schemars::JsonSchema;
use serde::{Deserialize, Serialize};

use crate::diff::{MissionDiff, SpatialChangeKind};
use crate::error::Result;

#[derive(Debug, Clone, Copy, PartialEq, Eq, Serialize, Deserialize, JsonSchema)]
pub struct WorldBounds2D {
    pub min_x: i32,
    pub max_x: i32,
    pub min_y: i32,
    pub max_y: i32,
}

pub fn mission_world_bounds(mission: &Mission, diff: Option<&MissionDiff>) -> WorldBounds2D {
    let mut xs = Vec::new();
    let mut ys = Vec::new();
    for u in &mission.body.units {
        xs.push(u.pos[0]);
        ys.push(u.pos[1]);
    }
    for o in &mission.body.objects {
        xs.push(o.pos[0]);
        ys.push(o.pos[1]);
    }
    for p in &mission.body.pickups {
        xs.push(p.pos[0]);
        ys.push(p.pos[1]);
    }
    for n in &mission.body.nav_points {
        xs.push(n.pos[0]);
        ys.push(n.pos[1]);
    }
    if let Some(d) = diff {
        for sc in &d.spatial_changes {
            if let Some(bp) = sc.before_pos {
                xs.push(bp[0]);
                ys.push(bp[1]);
            }
            if let Some(ap) = sc.after_pos {
                xs.push(ap[0]);
                ys.push(ap[1]);
            }
        }
    }
    if xs.is_empty() {
        let half_x = mission.environment.map_size[0].abs().max(500);
        let half_y = mission.environment.map_size[1].abs().max(500);
        return WorldBounds2D {
            min_x: -half_x,
            max_x: half_x,
            min_y: -half_y,
            max_y: half_y,
        };
    }
    let min_x = *xs.iter().min().unwrap();
    let max_x = *xs.iter().max().unwrap();
    let min_y = *ys.iter().min().unwrap();
    let max_y = *ys.iter().max().unwrap();
    let pad_x = ((max_x - min_x) / 8).max(100);
    let pad_y = ((max_y - min_y) / 8).max(100);
    WorldBounds2D {
        min_x: min_x - pad_x,
        max_x: max_x + pad_x,
        min_y: min_y - pad_y,
        max_y: max_y + pad_y,
    }
}

struct Canvas {
    w: usize,
    h: usize,
    pixels: Vec<u8>,
}

impl Canvas {
    fn new(w: u32, h: u32, bg: [u8; 4]) -> Self {
        let w = w.max(64) as usize;
        let h = h.max(64) as usize;
        let mut pixels = vec![0u8; w * h * 4];
        for px in pixels.chunks_exact_mut(4) {
            px.copy_from_slice(&bg);
        }
        Self { w, h, pixels }
    }

    fn blend_px(&mut self, x: i32, y: i32, col: [u8; 4]) {
        if x < 0 || y < 0 || (x as usize) >= self.w || (y as usize) >= self.h {
            return;
        }
        let idx = ((y as usize) * self.w + (x as usize)) * 4;
        let a = col[3] as u32;
        if a == 255 {
            self.pixels[idx..idx + 4].copy_from_slice(&col);
        } else if a > 0 {
            let inv = 255 - a;
            for c in 0..3 {
                self.pixels[idx + c] =
                    ((col[c] as u32 * a + self.pixels[idx + c] as u32 * inv) / 255) as u8;
            }
            self.pixels[idx + 3] = 255;
        }
    }

    fn line(&mut self, x0: i32, y0: i32, x1: i32, y1: i32, col: [u8; 4]) {
        let dx = (x1 - x0).abs();
        let sx = if x0 < x1 { 1 } else { -1 };
        let dy = -(y1 - y0).abs();
        let sy = if y0 < y1 { 1 } else { -1 };
        let mut err = dx + dy;
        let mut x = x0;
        let mut y = y0;
        loop {
            self.blend_px(x, y, col);
            if x == x1 && y == y1 {
                break;
            }
            let e2 = 2 * err;
            if e2 >= dy {
                err += dy;
                x += sx;
            }
            if e2 <= dx {
                err += dx;
                y += sy;
            }
        }
    }

    fn fill_circle(&mut self, cx: i32, cy: i32, r: i32, col: [u8; 4]) {
        let r2 = r * r;
        for dy in -r..=r {
            for dx in -r..=r {
                if dx * dx + dy * dy <= r2 {
                    self.blend_px(cx + dx, cy + dy, col);
                }
            }
        }
    }

    fn stroke_circle(&mut self, cx: i32, cy: i32, r: i32, col: [u8; 4]) {
        let r_out = r * r;
        let r_in = (r - 1).max(0) * (r - 1).max(0);
        for dy in -r..=r {
            for dx in -r..=r {
                let d2 = dx * dx + dy * dy;
                if d2 <= r_out && d2 >= r_in {
                    self.blend_px(cx + dx, cy + dy, col);
                }
            }
        }
    }

    fn fill_rect(&mut self, cx: i32, cy: i32, half: i32, col: [u8; 4]) {
        for dy in -half..=half {
            for dx in -half..=half {
                self.blend_px(cx + dx, cy + dy, col);
            }
        }
    }

    fn fill_diamond(&mut self, cx: i32, cy: i32, r: i32, col: [u8; 4]) {
        for dy in -r..=r {
            let span = r - dy.abs();
            for dx in -span..=span {
                self.blend_px(cx + dx, cy + dy, col);
            }
        }
    }
}

/// Render a top-down tactical mission map as an RGBA8 PNG (zero display / GPU required).
pub fn render_mission_map_png(
    mission: &Mission,
    diff: Option<&MissionDiff>,
    width: u32,
    height: u32,
) -> Result<Vec<u8>> {
    let bounds = mission_world_bounds(mission, diff);
    let mut canvas = Canvas::new(width, height, [14, 19, 28, 255]);
    let pad = 24.0f64;
    let draw_w = (canvas.w as f64 - 2.0 * pad).max(1.0);
    let draw_h = (canvas.h as f64 - 2.0 * pad).max(1.0);
    let span_x = (bounds.max_x - bounds.min_x).max(1) as f64;
    let span_y = (bounds.max_y - bounds.min_y).max(1) as f64;
    let scale = (draw_w / span_x).min(draw_h / span_y);
    let ox = pad + (draw_w - span_x * scale) * 0.5;
    let oy = pad + (draw_h - span_y * scale) * 0.5;

    let to_px = |wx: i32, wy: i32| -> (i32, i32) {
        let px = ox + (wx - bounds.min_x) as f64 * scale;
        let py = oy + (bounds.max_y - wy) as f64 * scale;
        (px.round() as i32, py.round() as i32)
    };

    // Grid lines
    let grid_col = [28, 38, 54, 255];
    let step = ((span_x.max(span_y) / 8.0) / 100.0).ceil().max(1.0) as i32 * 100;
    let mut gx = (bounds.min_x / step) * step;
    while gx <= bounds.max_x {
        let (x, _) = to_px(gx, bounds.min_y);
        canvas.line(x, pad as i32, x, canvas.h as i32 - pad as i32, grid_col);
        gx += step;
    }
    let mut gy = (bounds.min_y / step) * step;
    while gy <= bounds.max_y {
        let (_, y) = to_px(bounds.min_x, gy);
        canvas.line(pad as i32, y, canvas.w as i32 - pad as i32, y, grid_col);
        gy += step;
    }

    // Patrol routes (nav point chains in unit orders)
    let route_col = [42, 130, 160, 180];
    for u in &mission.body.units {
        for o in &u.orders {
            if let Some(route) = o.route() {
                for pair in route.windows(2) {
                    if let (Some(a), Some(b)) = (
                        mission.body.nav_points.get(pair[0] as usize),
                        mission.body.nav_points.get(pair[1] as usize),
                    ) {
                        let (x0, y0) = to_px(a.pos[0], a.pos[1]);
                        let (x1, y1) = to_px(b.pos[0], b.pos[1]);
                        canvas.line(x0, y0, x1, y1, route_col);
                    }
                }
            }
        }
    }

    // Nav points: cyan rings
    for nav in &mission.body.nav_points {
        let (x, y) = to_px(nav.pos[0], nav.pos[1]);
        let col = if (nav.flags & 1) != 0 {
            [80, 140, 170, 200]
        } else {
            [56, 214, 240, 255]
        };
        canvas.stroke_circle(x, y, 5, col);
        canvas.fill_circle(x, y, 2, col);
    }

    // Models/Objects: amber squares
    for obj in &mission.body.objects {
        let (x, y) = to_px(obj.pos[0], obj.pos[1]);
        let col = match obj.object_type {
            0x0AFA => [60, 130, 255, 255],  // blue flag
            0x0AFB => [255, 70, 70, 255],   // red flag
            0x0AF2 => [245, 220, 60, 255],  // cyball
            _ => [240, 168, 56, 255],
        };
        canvas.fill_rect(x, y, 4, col);
    }

    // Pickups: Builder's green diamonds
    for pk in &mission.body.pickups {
        let (x, y) = to_px(pk.pos[0], pk.pos[1]);
        canvas.fill_diamond(x, y, 4, [64, 230, 112, 255]);
    }

    // Units: side-colored dots + heading tick + player ring
    for u in &mission.body.units {
        let (x, y) = to_px(u.pos[0], u.pos[1]);
        let col = match u.side {
            0 => [74, 168, 255, 255],  // friend
            1 => [240, 76, 76, 255],   // enemy
            _ => [240, 210, 82, 255],  // neutral
        };
        canvas.fill_circle(x, y, 4, col);
        if (u.flags & 0x20) != 0 {
            canvas.stroke_circle(x, y, 7, [255, 255, 255, 255]);
        }
        let rad = (u.angles[0] as f64).to_radians();
        let hx = x + (rad.sin() * 9.0).round() as i32;
        let hy = y - (rad.cos() * 9.0).round() as i32;
        canvas.line(x, y, hx, hy, [230, 235, 245, 220]);
    }

    // Optional before-and-after patch review overlay
    if let Some(d) = diff {
        for sc in &d.spatial_changes {
            match sc.change {
                SpatialChangeKind::Added => {
                    if let Some(ap) = sc.after_pos {
                        let (x, y) = to_px(ap[0], ap[1]);
                        canvas.stroke_circle(x, y, 9, [72, 255, 130, 255]);
                    }
                }
                SpatialChangeKind::Removed => {
                    if let Some(bp) = sc.before_pos {
                        let (x, y) = to_px(bp[0], bp[1]);
                        canvas.stroke_circle(x, y, 8, [255, 80, 80, 220]);
                        canvas.line(x - 6, y - 6, x + 6, y + 6, [255, 80, 80, 255]);
                        canvas.line(x - 6, y + 6, x + 6, y - 6, [255, 80, 80, 255]);
                    }
                }
                SpatialChangeKind::Moved => {
                    if let (Some(bp), Some(ap)) = (sc.before_pos, sc.after_pos) {
                        let (x0, y0) = to_px(bp[0], bp[1]);
                        let (x1, y1) = to_px(ap[0], ap[1]);
                        canvas.stroke_circle(x0, y0, 7, [255, 180, 60, 200]);
                        canvas.line(x0, y0, x1, y1, [255, 220, 70, 255]);
                        canvas.stroke_circle(x1, y1, 9, [72, 255, 130, 255]);
                    }
                }
                SpatialChangeKind::Modified => {
                    if let Some(ap) = sc.after_pos {
                        let (x, y) = to_px(ap[0], ap[1]);
                        canvas.stroke_circle(x, y, 9, [255, 210, 70, 255]);
                    }
                }
            }
        }
    }

    Ok(encode_rgba_png(
        canvas.w as u32,
        canvas.h as u32,
        &canvas.pixels,
    )?)
}
