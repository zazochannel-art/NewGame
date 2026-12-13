//! First mission, "A New Home" ("O casă nouă"): Milo has just found the house. Get in through the hole in
//! the wall, explore the kitchen (three places), find food for the inventory, take the cheese from the
//! kitchen table and bring it back to the nest by the hole, the safe spot. Being chased by the owner doesn't
//! fail the mission but costs a star.

use bevy::prelude::*;

/// The steps, in order.
#[derive(Clone, Copy, PartialEq, Eq, Debug, PartialOrd, Ord)]
pub enum Step {
    EnterHouse,
    Explore,
    FindFood,
    TakeCheese,
    ReturnHome,
    Done,
}

/// Places in the kitchen to visit: name, centre (x, z), radius.
pub const EXPLORE: [(&str, Vec2, f32); 3] = [
    ("sub masa din bucătărie", Vec2::new(-4.0, -3.0), 0.5),
    ("în dulapul deschis", Vec2::new(-6.33, -5.6), 0.3),
    ("în spatele frigiderului", Vec2::new(-1.53, -5.55), 0.22),
];
pub const FOOD_NEEDED: u32 = 3;
/// Finish within this many seconds for the time star.
pub const STAR_TIME: f32 = 300.0;

/// What the mission looks at each frame.
#[derive(Clone, Copy, Debug, Default)]
pub struct Observed {
    pub milo: Vec3,
    pub in_house: bool,
    /// Food items picked up this frame.
    pub food_picked: u32,
    pub carrying_cheese: bool,
    /// The cheese was just delivered to the nest.
    pub cheese_home: bool,
    /// The owner started a chase this frame.
    pub chase_started: bool,
}

#[derive(Resource, Debug, Clone)]
pub struct NewHome {
    pub step: Step,
    pub explored: [bool; 3],
    pub food: u32,
    pub chases: u32,
    pub time: f32,
}

impl Default for NewHome {
    fn default() -> Self {
        Self { step: Step::EnterHouse, explored: [false; 3], food: 0, chases: 0, time: 0.0 }
    }
}

impl NewHome {
    /// Advance with what happened this frame. Returns true the frame the mission is completed.
    pub fn update(&mut self, o: Observed, dt: f32) -> bool {
        if self.step == Step::Done {
            return false;
        }
        self.time += dt;
        self.chases += o.chase_started as u32;
        // Food and places count whenever they happen, so doing things early is never wasted.
        self.food += o.food_picked;
        for (i, (_, c, r)) in EXPLORE.iter().enumerate() {
            if o.milo.xz().distance(*c) < *r && o.milo.y < 0.4 {
                self.explored[i] = true;
            }
        }
        loop {
            let next = match self.step {
                Step::EnterHouse if o.in_house => Step::Explore,
                Step::Explore if self.explored.iter().all(|e| *e) => Step::FindFood,
                Step::FindFood if self.food >= FOOD_NEEDED => Step::TakeCheese,
                Step::TakeCheese if o.carrying_cheese || o.cheese_home => Step::ReturnHome,
                Step::ReturnHome if o.cheese_home => Step::Done,
                _ => break,
            };
            self.step = next;
        }
        self.step == Step::Done
    }

    /// 1 star for finishing, +1 if never chased, +1 if fast.
    pub fn stars(&self) -> u32 {
        1 + (self.chases == 0) as u32 + (self.time <= STAR_TIME) as u32
    }

    /// The objective list for the HUD.
    pub fn objectives(&self) -> String {
        let mark = |done: bool| if done { "[x]" } else { "[ ]" };
        let at = |s: Step| self.step > s;
        let mut out = String::new();
        out += &format!("{} Intră în casă prin gaura din perete\n", mark(at(Step::EnterHouse)));
        let n = self.explored.iter().filter(|e| **e).count();
        out += &format!("{} Explorează bucătăria ({n}/3)", mark(at(Step::Explore)));
        if self.step == Step::Explore {
            for (i, (name, _, _)) in EXPLORE.iter().enumerate() {
                if !self.explored[i] {
                    out += &format!("\n      – {name}");
                }
            }
        }
        out += &format!("\n{} Găsește mâncare ({}/{FOOD_NEEDED}): firimituri, semințe...\n", mark(at(Step::FindFood)), self.food.min(FOOD_NEEDED));
        out += &format!("{} Ia cașcavalul de pe masa din bucătărie\n", mark(at(Step::TakeCheese)));
        out += &format!("{} Du-l în cuib, lângă gaura din perete (loc sigur)\n", mark(at(Step::ReturnHome)));
        out += &format!("Nedetectat: {}", if self.chases == 0 { "da".to_string() } else { format!("nu ({} urmăriri)", self.chases) });
        out
    }

    pub fn summary(&self) -> String {
        format!(
            "MISIUNE REUȘITĂ: O casă nouă\nTimp {:.0} s   Mâncare {}   Urmăriri {}\nStele: {}/3",
            self.time,
            self.food,
            self.chases,
            self.stars()
        )
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn exploration_spots_are_open_floor_milo_can_reach() {
        let level = crate::world::house::Level::build();
        for (name, c, _) in EXPLORE {
            let y = level.ground_under(c, 0.05, 0.0, 0.2);
            assert!(y < 0.4, "{name}: ground at {y}");
            assert!(!level.inside_any(Vec3::new(c.x, y + 0.05, c.y)), "{name} is inside furniture");
        }
    }

    #[test]
    fn steps_in_order() {
        let mut m = NewHome::default();
        let outside = Observed { milo: Vec3::new(3.0, 0.0, 8.0), ..default() };
        m.update(outside, 1.0);
        assert_eq!(m.step, Step::EnterHouse);
        m.update(Observed { in_house: true, ..outside }, 1.0);
        assert_eq!(m.step, Step::Explore);
        for (_, c, _) in EXPLORE {
            m.update(Observed { in_house: true, milo: Vec3::new(c.x, 0.0, c.y), ..default() }, 1.0);
        }
        assert_eq!(m.step, Step::FindFood);
        m.update(Observed { in_house: true, food_picked: 2, ..default() }, 1.0);
        assert_eq!(m.step, Step::FindFood);
        m.update(Observed { in_house: true, food_picked: 1, ..default() }, 1.0);
        assert_eq!(m.step, Step::TakeCheese);
        m.update(Observed { in_house: true, carrying_cheese: true, ..default() }, 1.0);
        assert_eq!(m.step, Step::ReturnHome);
        assert!(m.update(Observed { in_house: true, cheese_home: true, ..default() }, 1.0));
        assert_eq!((m.step, m.stars()), (Step::Done, 3));
        assert!(!m.update(Observed::default(), 1.0), "completes once");
    }

    #[test]
    fn early_progress_counts_and_chases_cost_a_star() {
        let mut m = NewHome::default();
        // Picked up food and visited the table before the steps asked for it.
        m.update(Observed { in_house: true, food_picked: 3, milo: Vec3::new(-4.0, 0.0, -3.0), chase_started: true, ..default() }, 1.0);
        assert!(m.explored[0] && m.food == 3);
        m.update(Observed { in_house: true, milo: Vec3::new(-6.33, 0.13, -5.6), ..default() }, 1.0);
        m.update(Observed { in_house: true, milo: Vec3::new(-1.53, 0.0, -5.55), ..default() }, 1.0);
        assert_eq!(m.step, Step::TakeCheese, "skips straight past the steps already done");
        // Standing on the table above the exploration spot doesn't count as being under it.
        let mut n = NewHome::default();
        n.update(Observed { milo: Vec3::new(-4.0, 0.78, -3.0), ..default() }, 1.0);
        assert!(!n.explored[0]);
        m.update(Observed { cheese_home: true, ..default() }, STAR_TIME);
        assert_eq!((m.step, m.stars()), (Step::Done, 1));
    }
}
