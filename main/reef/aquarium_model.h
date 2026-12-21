#ifndef AQUARIUM_MODEL_H
#define AQUARIUM_MODEL_H

#include <cstddef>
#include <cstdint>

namespace aquarium
{
constexpr int width = 240;
constexpr int height = 240;
constexpr unsigned fish_capacity = 10;
constexpr unsigned food_capacity = 12;
constexpr unsigned seaweed_count = 10;
constexpr unsigned soft_coral_count = 2;
constexpr unsigned coral_count = soft_coral_count + 1;
constexpr unsigned habitat_count = seaweed_count + coral_count;
constexpr unsigned torch_coral_index = seaweed_count + soft_coral_count;
constexpr int seaweed_segment_height = 4;

enum class Species : uint8_t
{
    // Append new species so existing save IDs keep their meaning.
    NeonTetra,
    Goldfish,
    Angelfish,
    YellowtailDamselfish,
    OrangeShoulderTang,
    BlueTang,
    Firefish,
    BloodParrot,
    GreenTigerBarb,
    StrawberryDottyback,
    BlackClownfish,
    SilverArowana,
    ThreadfinButterflyfish,
    Count
};

enum Diet : uint8_t
{
    PelletsOnly = 0,
    GrazeAlgae = 1,
    GrazeCoral = 2,
    HuntFish = 4
};

struct SpeciesInfo
{
    const char *name;
    uint8_t adult_width;
    uint8_t adult_height;
    float maturity_seconds;
    float lifespan_seconds;
    float swim_speed;
    float digestion_seconds;
    float breeding_interval;
    float starvation_tolerance;
    uint8_t diet;
    float prey_width_ratio;
};

const SpeciesInfo &speciesInfo(Species species);

enum class FishLife : uint8_t
{
    Empty,
    Alive,
    Dying
};

constexpr float death_animation_seconds = 3.0f;

struct Fish
{
    float x;
    float y;
    float vx;
    float vy;
    float destination_x;
    float destination_y;
    float age_seconds;
    float growth_seconds;
    float lifespan_seconds;
    float breeding_cooldown;
    float dying_seconds;
    float fullness;
    float starvation_seconds;
    float turn_hold_seconds;
    Species species;
    FishLife life;
    uint8_t meals_since_breeding;
    bool faces_right;
    bool steering_right; // Intended direction lets the turn begin while the fish slows down.
    bool was_foraging;

    float sizeFraction() const;
    int pixelWidth() const;
    int pixelHeight() const;
    bool canBreed() const;
};

struct Food
{
    float x;
    float y;
    float remaining_seconds; // Counts down after the pellet reaches the bottom.
};

enum class HabitatSpecies : uint8_t
{
    FeatherCaulerpa,
    SeaLettuce,
    Halimeda,
    PulsingXenia,
    LeatherCoral,
    DragonSoulTorch,
    Count
};

struct HabitatInfo
{
    uint8_t adult_height;
    uint8_t food_kind;
    float growth_seconds;
    float renewal_seconds;
    float remnant;
    float bite;
    float fullness_per_bite;
};

const HabitatInfo &habitatInfo(HabitatSpecies species);

struct HabitatPatch
{
    HabitatSpecies species;
    int x;
    int base_y;
    int lean;
    uint8_t size_percent;
    float growth;
    float age_seconds;
    bool foreground;

    bool rootOnly() const;
    int segments() const;
    int tipX() const;
    int tipY() const;
};

enum class BottomSpecies : uint8_t
{
    EmeraldCrab,
    CleanerShrimp,
    TrochusSnail,
    Count
};

constexpr int bottom_sand_y = 218;
constexpr unsigned bottom_dweller_count = static_cast<unsigned>(BottomSpecies::Count);

struct BottomSpeciesInfo
{
    uint8_t adult_width;
    uint8_t adult_height;
    float speed;
    float maturity_seconds;
    float lifespan_seconds;
    float forage_interval;
    float algae_bite;
    bool eats_pellets;
};

const BottomSpeciesInfo &bottomSpeciesInfo(BottomSpecies species);

struct BottomDweller
{
    BottomSpecies species;
    float x;
    float feet_y;
    float age_seconds;
    float forage_cooldown;
    float reef_wait_seconds;
    uint8_t waypoint;
    bool faces_right;
    bool moving;

    bool visible() const;
    float sizeFraction() const;
    int pixelWidth() const;
    int pixelHeight() const;
};

class Tank
{
public:
    void reset(uint32_t seed);
    void resetWithRandomFish(uint32_t seed);
    bool addFish(Species species);
    bool feed();
    bool update(float seconds);
    unsigned population() const;

    struct FishRecord
    {
        uint16_t age_tenths;
        uint16_t growth_tenths;
        uint16_t lifespan_tenths;
        uint16_t cooldown_tenths;
        Species species;
        uint8_t meals_since_breeding;
    };

    struct BottomDwellerRecord
    {
        uint16_t age_tenths;
        uint16_t x_tenths;
        uint16_t feet_y_tenths;
        uint16_t forage_cooldown_tenths;
        uint8_t waypoint; // Sand waypoint (0-3) or a tagged reef waypoint.
        uint8_t faces_right;
    };

    struct Save
    {
        uint16_t version;
        uint16_t count;
        FishRecord fish[fish_capacity];
        uint16_t fullness_thousandths[fish_capacity];
        uint16_t starvation_tenths[fish_capacity];
        uint16_t seaweed_growth_thousandths[seaweed_count];
        uint16_t coral_growth_thousandths[soft_coral_count];
        uint16_t habitat_age_seconds[torch_coral_index];
        uint16_t recruitment_tenths;
        BottomDwellerRecord bottom_dwellers[bottom_dweller_count];
        // Appended in version 7 to preserve the layout of the older saves.
        uint16_t torch_growth_thousandths;
        uint16_t torch_age_seconds;
    };

    Save snapshot() const;
    bool restore(const Save &save, uint32_t seed, std::size_t stored_size = sizeof(Save));

    Fish fish[fish_capacity];
    Food food[food_capacity];
    HabitatPatch habitat[habitat_count];
    BottomDweller bottom_dwellers[bottom_dweller_count];

private:
    uint32_t random_state;
    float recruitment_seconds;
    float randomBetween(float minimum, float maximum);
    void chooseCruiseDestination(Fish &fish);
    void clear(uint32_t seed);
    void startBottomDweller(unsigned index, float age_seconds);
    void updateBottomDwellers(float seconds, const bool *claimed);
    Fish *spawn(Species species, float x, float y, bool replace_dying = false);
    bool updateStep(float seconds);
    bool breed(float nursery_cover);
    bool recruit(float seconds, float algae_cover, float coral_cover);
};

class ShakeDetector
{
public:
    bool sample(int16_t x, int16_t y, int16_t z, uint32_t now);

private:
    int16_t previous[3] = {};
    uint32_t sample_time = 0;
    uint32_t pulse_time = 0;
    uint32_t feed_time = 0;
    int8_t pulse_axis = -1;
    bool pulse_positive = false;
    bool has_sample = false;
    bool has_fed = false;
};
}

#endif
