#pragma once
// What the launcher does with its entries: launching, autolaunch, favourites, the extra tabs,
// renaming and trashing games, the System menu and the launcher options.
#include <string>
#include <vector>

#include "model.h"

bool loadModel(Model& m);
bool readAutoStartId(std::string& category, std::string& name);
void toggleAutoStart(Model& m);
bool canRunOnMali(const Entry& e);      // ARM's driver is installed and chosen, and the game can run on it
bool runsOnMali(const Entry& e);        // ... and the player hasn't kept it on Mesa
void keepOnMesa(const Entry& e, bool mesa);     // the player's choice for one game (L2 + R2)
bool launch(const Model& m, const Entry& e);
void restoreCursor(Model& m);
void addAllGamesTab(Model& m);
void loadFavorites(Model& m);
void addMyListTab(Model& m);
void addExternalTab(Model& m);
void loadRecents(Model& m);
void addRecentTab(Model& m);
void addRecent(Model& m, const Entry& e);
void loadPlayTime(Model& m);
void addMostPlayedTab(Model& m);
void toggleFavorite(Model& m);
std::string renameEntry(Model& m, const Entry& e, const std::string& newName);
std::string deleteEntry(Model& m, const Entry& e);
void extractSystemMenu(Model& m);
void applySettingsCommand(Model& m);
std::vector<PowerItem> powerItems();
void loadSettings(Model& m);
bool hideable(const Category& c);
