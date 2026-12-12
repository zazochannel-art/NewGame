//! Player settings: graphics quality, mouse sensitivity, camera distance/height, field of view. Kept in
//! `settings.cfg` (simple `key = value` lines) next to the game; `LI_QUALITY=low|medium|high|ultra`
//! overrides the quality for a run. F10 cycles the quality in game.

use bevy::anti_alias::taa::TemporalAntiAliasing;
use bevy::camera::Hdr;
use bevy::light::CascadeShadowConfigBuilder;
use bevy::pbr::{ScreenSpaceAmbientOcclusion, ScreenSpaceAmbientOcclusionQualityLevel};
use bevy::post_process::bloom::Bloom;
use bevy::prelude::*;
use bevy::render::view::Tonemapping;
use std::path::PathBuf;

use crate::camera::MainCamera;
use crate::world::{Lamp, Sun};

#[derive(Clone, Copy, PartialEq, Eq, Debug, Default)]
pub enum Quality {
    Low,
    Medium,
    #[default]
    High,
    Ultra,
}

impl Quality {
    pub fn name(self) -> &'static str {
        match self {
            Quality::Low => "Low",
            Quality::Medium => "Medium",
            Quality::High => "High",
            Quality::Ultra => "Ultra",
        }
    }
    pub fn parse(s: &str) -> Option<Self> {
        match s.trim().to_ascii_lowercase().as_str() {
            "low" => Some(Quality::Low),
            "medium" => Some(Quality::Medium),
            "high" => Some(Quality::High),
            "ultra" => Some(Quality::Ultra),
            _ => None,
        }
    }
    pub fn next(self) -> Self {
        match self {
            Quality::Low => Quality::Medium,
            Quality::Medium => Quality::High,
            Quality::High => Quality::Ultra,
            Quality::Ultra => Quality::Low,
        }
    }
}

#[derive(Resource, Clone, Debug, PartialEq)]
pub struct Settings {
    pub quality: Quality,
    /// Mouse look speed (1.0 = default).
    pub sensitivity: f32,
    pub invert_y: bool,
    /// Camera distance behind Milo and height of the point it looks at, in metres.
    pub camera_distance: f32,
    pub camera_height: f32,
    pub fov_degrees: f32,
    /// Master volume 0..1 and music on/off.
    pub volume: f32,
    pub music: bool,
}

impl Default for Settings {
    fn default() -> Self {
        Self { quality: Quality::High, sensitivity: 1.0, invert_y: false, camera_distance: 1.4, camera_height: 0.12, fov_degrees: 70.0, volume: 0.8, music: true }
    }
}

impl Settings {
    pub fn parse(text: &str) -> Self {
        let mut s = Settings::default();
        for line in text.lines() {
            let Some((k, v)) = line.split_once('=') else { continue };
            let (k, v) = (k.trim(), v.trim());
            let num = v.parse::<f32>().ok().filter(|x| x.is_finite());
            match k {
                "quality" => s.quality = Quality::parse(v).unwrap_or(s.quality),
                "sensitivity" => s.sensitivity = num.unwrap_or(s.sensitivity).clamp(0.1, 5.0),
                "invert_y" => s.invert_y = v == "true" || v == "1",
                "camera_distance" => s.camera_distance = num.unwrap_or(s.camera_distance).clamp(0.5, 6.0),
                "camera_height" => s.camera_height = num.unwrap_or(s.camera_height).clamp(0.0, 1.0),
                "fov" => s.fov_degrees = num.unwrap_or(s.fov_degrees).clamp(40.0, 110.0),
                "volume" => s.volume = num.unwrap_or(s.volume).clamp(0.0, 1.0),
                "music" => s.music = !(v == "false" || v == "0"),
                _ => {}
            }
        }
        s
    }
    pub fn to_text(&self) -> String {
        format!(
            "# MOUSE: Life in the House settings\nquality = {}\nsensitivity = {:.2}\ninvert_y = {}\ncamera_distance = {:.2}\ncamera_height = {:.2}\nfov = {:.0}\nvolume = {:.2}\nmusic = {}\n",
            self.quality.name().to_ascii_lowercase(),
            self.sensitivity,
            self.invert_y,
            self.camera_distance,
            self.camera_height,
            self.fov_degrees,
            self.volume,
            self.music
        )
    }
}

fn settings_path() -> PathBuf {
    std::env::current_exe()
        .ok()
        .and_then(|p| p.parent().map(|d| d.join("settings.cfg")))
        .unwrap_or_else(|| PathBuf::from("settings.cfg"))
}

pub fn load() -> Settings {
    let mut s = std::fs::read_to_string(settings_path()).map(|t| Settings::parse(&t)).unwrap_or_default();
    if let Some(q) = std::env::var("LI_QUALITY").ok().and_then(|v| Quality::parse(&v)) {
        s.quality = q;
    }
    s
}

pub fn save(s: &Settings) {
    if let Err(e) = std::fs::write(settings_path(), s.to_text()) {
        warn!("could not save settings: {e}");
    }
}

pub struct SettingsPlugin;

impl Plugin for SettingsPlugin {
    fn build(&self, app: &mut App) {
        app.insert_resource(load()).add_systems(Update, (keys, apply_graphics.run_if(resource_changed::<Settings>)).chain());
    }
}

fn keys(keys: Res<ButtonInput<KeyCode>>, mut settings: ResMut<Settings>) {
    if keys.just_pressed(KeyCode::F10) {
        settings.quality = settings.quality.next();
        info!("graphics quality: {}", settings.quality.name());
        save(&settings);
    }
}

/// Low: no shadows, no MSAA. Medium: sun shadows, 4x MSAA. High: + HDR, bloom, filmic tonemapping, lamp
/// shadows. Ultra: + screen-space ambient occlusion with temporal anti-aliasing, more shadow cascades.
fn apply_graphics(
    mut commands: Commands,
    settings: Res<Settings>,
    camera: Single<(Entity, &mut Projection), With<MainCamera>>,
    mut sun: Query<(Entity, &mut DirectionalLight), With<Sun>>,
    mut lamps: Query<&mut PointLight, With<Lamp>>,
) {
    let q = settings.quality;
    let (cam, mut projection) = camera.into_inner();
    if let Projection::Perspective(p) = &mut *projection {
        p.fov = settings.fov_degrees.to_radians();
    }
    let mut c = commands.entity(cam);
    c.remove::<(ScreenSpaceAmbientOcclusion, TemporalAntiAliasing, Bloom, Hdr)>();
    match q {
        Quality::Low => {
            c.insert((Msaa::Off, Tonemapping::ReinhardLuminance));
        }
        Quality::Medium => {
            c.insert((Msaa::Sample4, Tonemapping::TonyMcMapface));
        }
        Quality::High => {
            c.insert((Msaa::Sample4, Hdr, Bloom { intensity: 0.08, ..Bloom::NATURAL }, Tonemapping::TonyMcMapface));
        }
        Quality::Ultra => {
            c.insert((
                Msaa::Off,
                Hdr,
                Bloom { intensity: 0.08, ..Bloom::NATURAL },
                Tonemapping::TonyMcMapface,
                TemporalAntiAliasing::default(),
                ScreenSpaceAmbientOcclusion { quality_level: ScreenSpaceAmbientOcclusionQualityLevel::High, ..default() },
            ));
        }
    }
    for (e, mut light) in &mut sun {
        light.shadow_maps_enabled = q != Quality::Low;
        let cascades = if q == Quality::Ultra { 4 } else { 3 };
        commands.entity(e).insert(
            CascadeShadowConfigBuilder { num_cascades: cascades, first_cascade_far_bound: 3.0, maximum_distance: 30.0, ..default() }.build(),
        );
    }
    for mut lamp in &mut lamps {
        lamp.shadow_maps_enabled = matches!(q, Quality::High | Quality::Ultra);
    }
    commands.insert_resource(bevy::light::DirectionalLightShadowMap { size: if q == Quality::Ultra { 4096 } else { 2048 } });
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn settings_round_trip_and_bad_values() {
        let s = Settings { quality: Quality::Ultra, sensitivity: 1.5, invert_y: true, camera_distance: 2.0, camera_height: 0.2, fov_degrees: 80.0, volume: 0.35, music: false };
        assert_eq!(Settings::parse(&s.to_text()), s);
        let bad = Settings::parse("quality = potato\nsensitivity = NaN\nfov = 500\njunk line");
        assert_eq!(bad.quality, Quality::High);
        assert_eq!(bad.sensitivity, 1.0);
        assert_eq!(bad.fov_degrees, 110.0);
    }
}
