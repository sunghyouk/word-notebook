#include <cstddef>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <optional>
#include <sstream>
#include <string>

#include "json.hpp"

namespace fs = std::filesystem;
using json = nlohmann::json;

const fs::path kDataPath = "data/words.json";

std::string trim(const std::string &s) {
  const auto first = s.find_first_not_of(" \t\r\n");
  if (first == std::string::npos)
    return "";
  const auto last = s.find_last_not_of(" \t\r\n");
  return s.substr(first, last - first + 1);
}

json parse_tags(const std::string &line) {
  json tags = json::array();
  std::stringstream ss(line);
  std::string token;
  while (std::getline(ss, token, ',')) {
    token = trim(token);
    if (!token.empty()) {
      tags.push_back(token);
    }
  }
  return tags;
}

std::string today_string() {
  std::time_t now = std::time(nullptr);
  std::tm *local = std::localtime(&now);
  std::ostringstream oss;
  oss << std::put_time(local, "%Y-%m-%d");
  return oss.str();
}

int parse_rating(const std::string &s, int fallback = 0) {
  if (s.empty())
    return fallback;
  try {
    int val = std::stoi(s);
    if (val < 0)
      return 0;
    if (val > 5)
      return 5;
    return val;
  } catch (...) {
    return fallback;
  }
}

std::string prompt_line(const std::string &label) {
  std::cout << label;
  std::string line;
  std::getline(std::cin, line);
  return trim(line);
}

json load_words() {
  if (!fs::exists(kDataPath) || fs::file_size(kDataPath) == 0) {
    return json::array();
  }
  std::ifstream in(kDataPath);
  if (!in.is_open()) {
    return json::array();
  }
  try {
    json data;
    in >> data;
    return data.is_array() ? data : json::array();
  } catch (const json::parse_error &) {
    return json::array();
  }
}

void save_words(const json &words) {
  fs::create_directories(kDataPath.parent_path());
  std::ofstream out(kDataPath);
  out << words.dump(2) << '\n';
}

std::string next_id(const json &words) {
  int max_num = 0;
  for (const auto &item : words) {
    std::string id = item.value("id", "");
    if (id.rfind("w-", 0) == 0 && id.size() > 2) {
      try {
        int num = std::stoi(id.substr(2));
        if (num > max_num)
          max_num = num;
      } catch (...) {
      }
    }
  }
  std::ostringstream oss;
  oss << "w-" << std::setw(4) << std::setfill('0') << (max_num + 1);
  return oss.str();
}

std::optional<std::size_t> find_index_by_id(const json &words,
                                            const std::string &id) {
  for (std::size_t i = 0; i < words.size(); ++i) {
    if (words[i].value("id", "") == id) {
      return i;
    }
  }
  return std::nullopt;
}

void print_summary(const json &item) {
  std::string id = item.value("id", "");
  std::string lang = item.value("language", "");
  std::string word = item.value("word", "");
  std::string code = item.value("strongCode", "");
  int rating = item.value("rating", 0);

  std::string first_meaning;
  if (item.contains("meanings") && item["meanings"].is_array() &&
      !item["meanings"].empty()) {
    first_meaning = item["meanings"][0].get<std::string>();
  }

  std::cout << "[" << id << "] (" << lang << ") " << word;
  if (!code.empty())
    std::cout << " [" << code << "]";
  std::cout << " ★" << rating;
  if (!first_meaning.empty())
    std::cout << " — " << first_meaning;
  std::cout << '\n';
}

void print_detail(const json &item) {
  std::cout << "\n----------------------------------------\n";
  std::cout << "ID: " << item.value("id", "")
            << " | 언어: " << item.value("language", "")
            << " | 별점: " << item.value("rating", 0) << "/5"
            << " | 수정일: " << item.value("updatedAt", "") << '\n';
  std::cout << "단어: " << item.value("word", "");
  std::string tr = item.value("transliteration", "");
  if (!tr.empty())
    std::cout << " (" << tr << ")";
  std::cout << '\n';

  std::string code = item.value("strongCode", "");
  if (!code.empty())
    std::cout << "스트롱코드: " << code << '\n';

  if (item.contains("tags") && item["tags"].is_array() &&
      !item["tags"].empty()) {
    std::cout << "태그: ";
    for (std::size_t i = 0; i < item["tags"].size(); ++i) {
      if (i > 0)
        std::cout << ", ";
      std::cout << item["tags"][i].get<std::string>();
    }
    std::cout << '\n';
  }

  std::cout << "뜻:\n";
  if (item.contains("meanings") && item["meanings"].is_array()) {
    for (std::size_t i = 0; i < item["meanings"].size(); ++i) {
      std::cout << "  " << (i + 1) << ". "
                << item["meanings"][i].get<std::string>() << '\n';
    }
  }

  if (item.contains("examples") && item["examples"].is_array() &&
      !item["examples"].empty()) {
    std::cout << "예문:\n";
    for (const auto &ex : item["examples"]) {
      std::cout << "  - " << ex.value("text", "");
      std::string src = ex.value("source", "");
      if (!src.empty())
        std::cout << " (" << src << ")";
      std::cout << '\n';
    }
  }
  std::cout << "----------------------------------------\n";
}

void add_word(json &words) {
  std::cout << "\n=== 새 단어 추가 ===\n";
  std::string language = prompt_line("언어 (영어/히브리어/그리스어): ");
  std::string word = prompt_line("단어: ");
  if (word.empty()) {
    std::cout << "단어가 비어 있어 취소합니다.\n";
    return;
  }

  std::string transliteration = prompt_line("음역/발음 (선택): ");
  std::string strong_code = prompt_line("스트롱코드 (선택, 예: G2631): ");
  std::string meaning = prompt_line("첫 번째 뜻: ");
  std::string example_text = prompt_line("예문 (선택): ");
  std::string example_source =
      example_text.empty() ? "" : prompt_line("예문 출처 (예: 로마서 8:1): ");
  int rating = parse_rating(prompt_line("별점 0~5 (기본 0): "), 0);
  std::string tags_line = prompt_line("태그 (쉼표 구분, 예: 확실,핵심): ");

  json entry = {
      {"id", next_id(words)},
      {"language", language},
      {"word", word},
      {"transliteration", transliteration},
      {"strongCode", strong_code},
      {"rating", rating},
      {"tags", parse_tags(tags_line)},
      {"meanings", meaning.empty() ? json::array() : json::array({meaning})},
      {"examples", json::array()},
      {"updatedAt", today_string()}};

  if (!example_text.empty()) {
    entry["examples"].push_back(
        {{"text", example_text}, {"source", example_source}});
  }

  words.push_back(entry);
  save_words(words);
  std::cout << "저장 완료! (" << entry["id"].get<std::string>() << ")\n";
}

void list_words(const json &words) {
  std::cout << "\n=== 전체 단어 목록 (" << words.size() << "개) ===\n";
  if (words.empty()) {
    std::cout << "저장된 단어가 없습니다.\n";
    return;
  }
  for (const auto &item : words) {
    print_summary(item);
  }
}

void search_words(const json &words) {
  std::string keyword =
      prompt_line("\n검색어 (단어/스트롱코드/뜻/언어/태그): ");
  if (keyword.empty()) {
    list_words(words);
    return;
  }

  int count = 0;
  for (const auto &item : words) {
    // 항목 전체를 문자열로 바꿔 간편하게 포함 여부 확인
    if (item.dump().find(keyword) != std::string::npos) {
      print_summary(item);
      ++count;
    }
  }
  if (count == 0) {
    std::cout << "일치하는 단어가 없습니다.\n";
  } else {
    std::cout << "총 " << count << "건 찾았습니다.\n";
  }
}

void edit_word(json &words) {
  std::string id = prompt_line("\n조회/수정할 단어 ID (예: w-0001): ");
  auto idx = find_index_by_id(words, id);
  if (!idx) {
    std::cout << "해당 ID를 찾을 수 없습니다.\n";
    return;
  }

  json &item = words[*idx];
  while (true) {
    print_detail(item);
    std::cout << "1) 새 뜻 추가  2) 예문 추가  3) 별점 변경  4) 태그 덮어쓰기  "
                 "0) 돌아가기\n";
    std::string choice = prompt_line("선택: ");

    if (choice == "1") {
      std::string new_meaning = prompt_line("추가할 뜻: ");
      if (!new_meaning.empty()) {
        item["meanings"].push_back(new_meaning);
        item["updatedAt"] = today_string();
        save_words(words);
        std::cout << "뜻이 추가되었습니다.\n";
      }
    } else if (choice == "2") {
      std::string text = prompt_line("추가할 예문: ");
      if (!text.empty()) {
        std::string source = prompt_line("출처 (선택): ");
        item["examples"].push_back({{"text", text}, {"source", source}});
        item["updatedAt"] = today_string();
        save_words(words);
        std::cout << "예문이 추가되었습니다.\n";
      }
    } else if (choice == "3") {
      int new_rating =
          parse_rating(prompt_line("새 별점 (0~5): "), item.value("rating", 0));
      item["rating"] = new_rating;
      item["updatedAt"] = today_string();
      save_words(words);
      std::cout << "별점이 변경되었습니다.\n";
    } else if (choice == "4") {
      std::string tags_line = prompt_line("새 태그 목록 (쉼표 구분): ");
      item["tags"] = parse_tags(tags_line);
      item["updatedAt"] = today_string();
      save_words(words);
      std::cout << "태그가 변경되었습니다.\n";
    } else if (choice == "0") {
      break;
    }
  }
}

void delete_word(json &words) {
  std::string id = prompt_line("\n삭제할 단어 ID (예: w-0001): ");
  auto idx = find_index_by_id(words, id);
  if (!idx) {
    std::cout << "해당 ID를 찾을 수 없습니다.\n";
    return;
  }

  print_summary(words[*idx]);
  std::string confirm = prompt_line("정말 삭제할까요? (y/N): ");
  if (confirm == "y" || confirm == "Y") {
    words.erase(words.begin() + static_cast<std::ptrdiff_t>(*idx));
    save_words(words);
    std::cout << "삭제되었습니다.\n";
  } else {
    std::cout << "삭제를 취소했습니다.\n";
  }
}

int main() {
  json words = load_words();

  while (true) {
    std::cout << "\n=== 나만의 단어 노트 ===\n"
              << "1) 단어 추가\n"
              << "2) 전체 목록 보기\n"
              << "3) 검색하기\n"
              << "4) 상세 보기 / 수정 (새 뜻·예문·별점·태그)\n"
              << "5) 단어 삭제\n"
              << "0) 종료\n";

    std::string choice = prompt_line("메뉴 선택: ");
    if (choice == "1")
      add_word(words);
    else if (choice == "2")
      list_words(words);
    else if (choice == "3")
      search_words(words);
    else if (choice == "4")
      edit_word(words);
    else if (choice == "5")
      delete_word(words);
    else if (choice == "0")
      break;
    else
      std::cout << "메뉴 번호를 다시 선택해 주세요.\n";
  }

  std::cout << "프로그램을 종료합니다.\n";
  return 0;
}
