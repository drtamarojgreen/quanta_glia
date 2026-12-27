#ifndef SDD_QUANTA_GLIA_CLASS_H
#define SDD_QUANTA_GLIA_CLASS_H
#include <map>
#include <string>
void quanta_glia_extraction_card(const std::map<std::string, std::string>& facts);
void max_repos_limit_verification_card(const std::map<std::string, std::string>& facts);
void custom_config_verification_card(const std::map<std::string, std::string>& facts);
void no_target_files_verification_card(const std::map<std::string, std::string>& facts);
void repo_cloning_verification_card(const std::map<std::string, std::string>& facts);
void cache_pruning_verification_card(const std::map<std::string, std::string>& facts);
#endif
