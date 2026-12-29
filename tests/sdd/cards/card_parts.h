#pragma once
// The parts of a card, which the cardrunner can run and bypass by name on their own. A card
// runs its parts in order, and what they measure is checked against the card's fact file.
#include <functional>
#include <map>
#include <string>
#include <vector>

struct CardPart {
    std::string name;
    std::function<void()> run;
};

std::vector<CardPart> enhancements_parts(const std::map<std::string, std::string>& facts);
std::vector<CardPart> glia_audit_parts();
