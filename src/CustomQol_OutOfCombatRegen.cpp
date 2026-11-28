#include "Config.h"
#include "Map.h"
#include "Pet.h"
#include "Player.h"
#include "ScriptMgr.h"
#include "SpellAuras.h"
#include "SpellInfo.h"
#include "World.h"

#include <algorithm>
#include <string>

// How this works:
// The bonus is not paid out by this script. While a player meets the condition, the bonus is
// added to the two counters the core already uses for "mana per 5 seconds" and "health per
// 5 seconds" on gear, and taken out again when the condition ends. The core's own regeneration
// then pays it out together with everything else:
//   - Mana flows continuously, and the client animates the bar smoothly because it is told the rate.
//   - Health comes in the core's regular 2 second tick, together with Spirit and food.
// Pets have no such counters, so their health is paid out here once per second.

namespace {
	char const* const OOC_REGEN_KEY = "mod_custom_qol_outofcombatregen";

	constexpr uint32 PET_REGEN_INTERVAL = 1000; // Milliseconds between pet regeneration ticks
	constexpr uint32 MAX_DELAY = 3600 * 1000;   // Milliseconds, upper limit for the Delay setting

	// One block of settings from the config. There is one for the world and one for battlegrounds.
	struct RegenSet {
		uint32 delay;               // Milliseconds the condition has to hold before regeneration starts
		bool   pets;                // The pet regenerates health together with its owner
		bool   onlyWhileEating;     // Condition is "eating or drinking" instead of "out of combat"
		float  manaPctPerSecond;    // Percent of maximum mana restored per second
		float  healthPctPerSecond;  // Percent of maximum health restored per second

		bool IsEnabled() const { return manaPctPerSecond > 0.0f || healthPctPerSecond > 0.0f; }
	};

	// Used for keys that are missing in the config file.
	constexpr RegenSet WORLD_DEFAULTS = { 0, true, false, 3.33f, 3.33f };
	constexpr RegenSet BATTLEGROUND_DEFAULTS = { 5000, true, true, 5.0f, 5.0f };

	// Cached from the config, because OnPlayerUpdate runs for every player on every server tick.
	RegenSet worldSet = WORLD_DEFAULTS;
	RegenSet battlegroundSet = BATTLEGROUND_DEFAULTS;
	bool     arenaIsBattleground = false;

	struct OutOfCombatRegenData : public DataMap::Base {
		uint32 conditionTime = 0; // Milliseconds the condition has held, counted up to MAX_DELAY
		// What this script has currently added to the player's regeneration counters ("per 5 seconds" units).
		// Whatever is added here has to be removed again, so these are only changed in SetBonus.
		int32 manaBonus = 0;
		int32 healthBonus = 0;
		uint32 petTimer = 0;
		float  petHealthRemainder = 0.0f; // Fraction of a point left over from the last pet tick
	};

	RegenSet LoadRegenSet(std::string const& name, RegenSet const& defaults) {
		std::string const prefix = "CustomQol.OutOfCombatRegen." + name + ".";

		float delaySeconds = std::clamp(sConfigMgr->GetOption<float>(prefix + "Delay", float(defaults.delay) / 1000.0f), 0.0f, float(MAX_DELAY) / 1000.0f);

		RegenSet set;
		set.delay = uint32(delaySeconds * 1000.0f);
		set.pets = sConfigMgr->GetOption<bool>(prefix + "Pets", defaults.pets);
		set.onlyWhileEating = sConfigMgr->GetOption<bool>(prefix + "OnlyWhileEating", defaults.onlyWhileEating);
		set.manaPctPerSecond = std::clamp(sConfigMgr->GetOption<float>(prefix + "ManaPctPerSecond", defaults.manaPctPerSecond), 0.0f, 100.0f);
		set.healthPctPerSecond = std::clamp(sConfigMgr->GetOption<float>(prefix + "HealthPctPerSecond", defaults.healthPctPerSecond), 0.0f, 100.0f);
		return set;
	}

	// Returns the settings for the place the player is in, or nullptr if nothing applies there.
	RegenSet const* GetRegenSet(Player const* player) {
		Map const* map = player->FindMap();
		if (!map)
			return nullptr;

		if (map->IsBattleArena())
			return arenaIsBattleground ? &battlegroundSet : nullptr;

		return map->IsBattleground() ? &battlegroundSet : &worldSet;
	}

	// True while a food or drink effect is active. It does not matter which item it came from.
	bool IsEatingOrDrinking(Player const* player) {
		// Food and drink effects end when the player stands up, so this skips the aura search most of the time.
		if (!player->IsSitState())
			return false;

		for (auto const& [spellId, aurApp] : player->GetAppliedAuras()) {
			switch (aurApp->GetBase()->GetSpellInfo()->GetSpellSpecific()) {
				case SPELL_SPECIFIC_FOOD:
				case SPELL_SPECIFIC_DRINK:
				case SPELL_SPECIFIC_FOOD_AND_DRINK:
					return true;
				default:
					break;
			}
		}
		return false;
	}

	// Returns the settings to use if the player meets the condition right now, otherwise nullptr.
	RegenSet const* GetActiveRegenSet(Player const* player) {
		if (!player->IsAlive() || player->IsInCombat())
			return nullptr;

		RegenSet const* set = GetRegenSet(player);
		if (!set || !set->IsEnabled())
			return nullptr;

		if (set->onlyWhileEating && !IsEatingOrDrinking(player))
			return nullptr;

		return set;
	}

	// The core multiplies mana regeneration by this. Same calculation as in Player::Regenerate.
	float GetCoreManaRate(Player const* player) {
		float rate = sWorld->getRate(RATE_POWER_MANA);
		if (sWorld->getBoolConfig(CONFIG_LOW_LEVEL_REGEN_BOOST) && player->GetLevel() < 15)
			rate *= 2.066f - (player->GetLevel() * 0.066f);
		return rate;
	}

	// Mana bonus in "mana per 5 seconds", the unit of the core's counter.
	int32 CalculateManaBonus(Player const* player, RegenSet const& set) {
		float rate = GetCoreManaRate(player);
		if (rate <= 0.0f)
			return 0;

		// Divided by the core's rate, so the result is the configured percentage and not a multiple of it.
		float perSecond = float(player->GetMaxPower(POWER_MANA)) * set.manaPctPerSecond / 100.0f / rate;
		return int32(perSecond * 5.0f + 0.5f);
	}

	// Health bonus in "health per 5 seconds", the unit of the core's counter.
	int32 CalculateHealthBonus(Player const* player, RegenSet const& set) {
		float perSecond = float(player->GetMaxHealth()) * set.healthPctPerSecond / 100.0f;
		return int32(perSecond * 5.0f + 0.5f);
	}

	// Changes the player's regeneration counters so that this script's share of them is exactly the given values.
	void SetBonus(Player* player, OutOfCombatRegenData* data, int32 manaBonus, int32 healthBonus) {
		if (manaBonus != data->manaBonus) {
			int32 change = manaBonus - data->manaBonus;
			player->ApplyManaRegenBonus(std::abs(change), change > 0);
			data->manaBonus = manaBonus;
		}

		if (healthBonus != data->healthBonus) {
			int32 change = healthBonus - data->healthBonus;
			player->ApplyHealthRegenBonus(std::abs(change), change > 0);
			data->healthBonus = healthBonus;
		}
	}

	void RegeneratePet(Player* player, OutOfCombatRegenData* data, RegenSet const& set, uint32 p_time) {
		data->petTimer += p_time;
		if (data->petTimer < PET_REGEN_INTERVAL)
			return;
		data->petTimer -= PET_REGEN_INTERVAL;

		Pet* pet = player->GetPet();
		if (!pet || !pet->IsAlive() || pet->IsInCombat() || pet->IsFullHealth())
			return;

		// Pay out whole points and keep the fraction, so small pets still fill at the configured rate.
		data->petHealthRemainder += float(pet->GetMaxHealth()) * set.healthPctPerSecond / 100.0f;
		int32 points = int32(data->petHealthRemainder);
		data->petHealthRemainder -= float(points);
		pet->ModifyHealth(points);
	}
} // namespace

class mod_custom_qol_outofcombatregen_world : public WorldScript {
public:

	mod_custom_qol_outofcombatregen_world() : WorldScript("mod_custom_qol_outofcombatregen_world", { WORLDHOOK_ON_AFTER_CONFIG_LOAD }) {}

	// Runs on startup and on ".reload config".
	void OnAfterConfigLoad(bool /*reload*/) override {
		arenaIsBattleground = sConfigMgr->GetOption<bool>("CustomQol.OutOfCombatRegen.ArenaIsBattleground", false);
		worldSet = LoadRegenSet("World", WORLD_DEFAULTS);
		battlegroundSet = LoadRegenSet("Battleground", BATTLEGROUND_DEFAULTS);
	}
};

class mod_custom_qol_outofcombatregen_player : public PlayerScript {
public:

	mod_custom_qol_outofcombatregen_player() : PlayerScript("mod_custom_qol_outofcombatregen_player", { PLAYERHOOK_ON_UPDATE }) {}

	// Runs right before the core's own regeneration in Player::Update, so a bonus that is
	// added or removed here already counts for the regeneration of the same update.
	void OnPlayerUpdate(Player* player, uint32 p_time) override {
		RegenSet const* set = GetActiveRegenSet(player);

		// Players who never met the condition get no data. Players who have data always
		// come through here, so a bonus that was added is removed when the condition ends.
		OutOfCombatRegenData* data = set ? player->CustomData.GetDefault<OutOfCombatRegenData>(OOC_REGEN_KEY) : player->CustomData.Get<OutOfCombatRegenData>(OOC_REGEN_KEY);
		if (!data)
			return;

		if (!set) {
			// Start over: the delay counts from the moment the condition is met again.
			SetBonus(player, data, 0, 0);
			*data = OutOfCombatRegenData();
			return;
		}

		bool delayPassed = data->conditionTime >= set->delay;
		data->conditionTime = std::min<uint32>(data->conditionTime + p_time, MAX_DELAY);
		if (!delayPassed) {
			SetBonus(player, data, 0, 0);
			return;
		}

		// Recalculated on every update, so level ups, gear changes and ".reload config" are picked up.
		SetBonus(player, data, CalculateManaBonus(player, *set), CalculateHealthBonus(player, *set));

		if (set->pets && set->healthPctPerSecond > 0.0f)
			RegeneratePet(player, data, *set, p_time);
	}
};

void AddSC_mod_custom_qol_outofcombatregen() {
	new mod_custom_qol_outofcombatregen_world();
	new mod_custom_qol_outofcombatregen_player();
}