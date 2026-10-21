#include "Player.h"
#include "Config.h"
#include "ScriptMgr.h"
#include "Spell.h"
#include "SpellInfo.h"

#include <array>

namespace {
	char const* const DUALSPEC_POWER_KEY = "mod_custom_qol_dualspecpower";

	struct DualSpecPowerData : public DataMap::Base {
		std::array<float, MAX_POWERS> pct{};
		std::array<bool, MAX_POWERS>  valid{};
	};
} // namespace

class mod_custom_qol_dualspecpower_player : public PlayerScript {
public:

	mod_custom_qol_dualspecpower_player() : PlayerScript("mod_custom_qol_dualspecpower_player", { PLAYERHOOK_ON_SPELL_CAST, PLAYERHOOK_ON_AFTER_SPEC_SLOT_CHANGED }) {}

	// Runs right before the spell's effects, i.e. before ActivateSpec zeroes power.
	void OnPlayerSpellCast(Player* player, Spell* spell, bool /*skipCheck*/) override {
		if (!spell || !spell->GetSpellInfo()->HasEffect(SPELL_EFFECT_TALENT_SPEC_SELECT))
			return;

		if (!sConfigMgr->GetOption<bool>("CustomQol.DualSpecPower.Enable", true))
			return;

		DualSpecPowerData* data = player->CustomData.GetDefault<DualSpecPowerData>(DUALSPEC_POWER_KEY);
		for (uint8 i = 0; i < MAX_POWERS; ++i) {
			Powers power = Powers(i);
			uint32 maxPower = player->GetMaxPower(power);
			data->valid[i] = maxPower > 0;
			data->pct[i] = maxPower > 0 ? float(player->GetPower(power)) / float(maxPower) : 0.0f;
		}
	}

	// Runs at the very end of ActivateSpec, after power was set to 0.
	void OnPlayerAfterSpecSlotChanged(Player* player, uint8 /*newSlot*/) override {
		DualSpecPowerData* data = player->CustomData.Get<DualSpecPowerData>(DUALSPEC_POWER_KEY);
		if (!data)
			return; // spec changed without the swap spell (e.g. GM removed dual spec)

		for (uint8 i = 0; i < MAX_POWERS; ++i) {
			if (!data->valid[i])
				continue;

			Powers power = Powers(i);
			uint32 maxPower = player->GetMaxPower(power);
			player->SetPower(power, uint32(float(maxPower) * data->pct[i] + 0.5f));
		}

		player->CustomData.Erase(DUALSPEC_POWER_KEY);
	}
};

void AddSC_mod_custom_qol_dualspecpower() {
	new mod_custom_qol_dualspecpower_player();
}