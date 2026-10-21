#include "Player.h"
#include "ScriptMgr.h"
#include "SpellInfo.h"
#include "SpellMgr.h"

namespace {

	// Mage teleport spells to capital cities (WotLK 3.3.5a), learned by all classes.
	// Server side, these cost no mana and consume no reagent.
	// The client still requires one Rune of Teleportation in the bags to start
	// the cast, so players buy one rune and keep it.

	constexpr uint8 SHATTRATH_TELEPORT_LEVEL = 61;
	constexpr uint8 DALARAN_TELEPORT_LEVEL = 71;

	constexpr uint32 AllianceTeleportSpells[] = {
		3561,  // Teleport: Stormwind
		3562,  // Teleport: Ironforge
		3565,  // Teleport: Darnassus
		32271, // Teleport: Exodar
	};

	constexpr uint32 HordeTeleportSpells[] = {
		3563,  // Teleport: Undercity
		3566,  // Teleport: Thunder Bluff
		3567,  // Teleport: Orgrimmar
		32272, // Teleport: Silvermoon
	};

	// Learned at level SHATTRATH_TELEPORT_LEVEL
	constexpr uint32 AllianceShattrathSpells[] = {
		33690, // Teleport: Shattrath
	};

	constexpr uint32 HordeShattrathSpells[] = {
		35715, // Teleport: Shattrath
	};

	// Learned at level DALARAN_TELEPORT_LEVEL (same spell for both factions)
	constexpr uint32 DalaranTeleportSpells[] = {
		53140, // Teleport: Dalaran
	};

	template <typename ContainerType>
	void MakeSpellsFree(ContainerType const& spellIds) {
		for (uint32 spellId : spellIds) {
			SpellInfo* spellInfo = const_cast<SpellInfo*>(sSpellMgr->GetSpellInfo(spellId));
			if (!spellInfo)
				continue;

			// Mana: these spells use ManaCostPercentage, but zero all fields to be safe.
			spellInfo->ManaCost = 0;
			spellInfo->ManaCostPerlevel = 0;
			spellInfo->ManaPerSecond = 0;
			spellInfo->ManaCostPercentage = 0;

			// Reagents: the server no longer checks for or consumes the rune.
			for (uint8 i = 0; i < MAX_SPELL_REAGENTS; ++i) {
				spellInfo->Reagent[i] = 0;
				spellInfo->ReagentCount[i] = 0;
			}
		}
	}

	template <typename ContainerType>
	void LearnSpells(Player* player, ContainerType const& spellIds) {
		for (uint32 spellId : spellIds) {
			if (!player->HasSpell(spellId))
				player->learnSpell(spellId);
		}
	}

	// Teaches every teleport the player qualifies for at their current level.
	// Called on login and on level change, so existing high-level characters
	// also receive Shattrath and Dalaran.
	void LearnTeleports(Player* player) {
		bool const  isAlliance = player->GetTeamId() == TEAM_ALLIANCE;
		uint8 const level = player->GetLevel();

		if (isAlliance)
			LearnSpells(player, AllianceTeleportSpells);
		else
			LearnSpells(player, HordeTeleportSpells);

		if (level >= SHATTRATH_TELEPORT_LEVEL) {
			if (isAlliance)
				LearnSpells(player, AllianceShattrathSpells);
			else
				LearnSpells(player, HordeShattrathSpells);
		}

		if (level >= DALARAN_TELEPORT_LEVEL)
			LearnSpells(player, DalaranTeleportSpells);
	}
} // namespace

class mod_custom_qol_teleport_world : public WorldScript {
public:

	mod_custom_qol_teleport_world() : WorldScript("mod_custom_qol_teleport_world", { WORLDHOOK_ON_BEFORE_WORLD_INITIALIZED }) {}

	void OnBeforeWorldInitialized() override {

		if (!sConfigMgr->GetOption<bool>("CustomQol.Teleport.Enable", true))
			return;

		MakeSpellsFree(AllianceTeleportSpells);
		MakeSpellsFree(HordeTeleportSpells);
		MakeSpellsFree(AllianceShattrathSpells);
		MakeSpellsFree(HordeShattrathSpells);
		MakeSpellsFree(DalaranTeleportSpells);
	}
};

class mod_custom_qol_teleport_player : public PlayerScript {
public:

	mod_custom_qol_teleport_player() : PlayerScript("mod_custom_qol_teleport_player", { PLAYERHOOK_ON_LOGIN, PLAYERHOOK_ON_LEVEL_CHANGED }) {}

	void OnPlayerLogin(Player* player) override {
		if (!sConfigMgr->GetOption<bool>("CustomQol.Teleport.Enable", true))
			return;
		LearnTeleports(player);
	}

	void OnPlayerLevelChanged(Player* player, uint8 /*oldLevel*/) override {
		if (!sConfigMgr->GetOption<bool>("CustomQol.Teleport.Enable", true))
			return;
		LearnTeleports(player);
	}
};

void AddSC_mod_custom_qol_teleport() {
	new mod_custom_qol_teleport_world();
	new mod_custom_qol_teleport_player();
}