#include <cstddef>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <optional>
#include <sstream>
#include <string>
#include <vector>

#include "json.hpp"

namespace fs = std::filesystem;
using json = nlohmann::json;

const fs::path kNotesPath = "data/notes.json";
const fs::path kSourcesPath = "data/sources.json";
const fs::path kConceptsPath = "data/concepts.json";

std::string trim(const std::string &s) {
  const auto first = s.find_first_not_of(" \t\r\n");
  if (first == std::string::npos)
    return "";
  const auto last = s.find_last_not_of(" \t\r\n");
  return s.substr(first, last - first + 1);
}

// null이나 누락된 키에서도 절대 에러 나지 않는 문자열 읽기
std::string get_str(const json &obj, const std::string &key) {
  if (!obj.contains(key) || !obj[key].is_string())
    return "";
  return obj[key].get<std::string>();
}

// 한글/히브리어/그리스어 UTF-8 문자가 깨지지 않게 글자 수 기준으로 자르기
std::string utf8_preview(const std::string &s, std::size_t max_chars = 24) {
  std::string out;
  std::size_t count = 0;
  for (std::size_t i = 0; i < s.size(); ++i) {
    unsigned char c = static_cast<unsigned char>(s[i]);
    if ((c & 0xC0) != 0x80) {
      if (count == max_chars) {
        out += "...";
        return out;
      }
      ++count;
    }
    out.push_back(s[i] == '\n' ? ' ' : s[i]);
  }
  return out;
}

std::string prompt_line(const std::string &label) {
  std::cout << label;
  std::string line;
  std::getline(std::cin, line);
  return trim(line);
}

// 임시 .md 파일을 nvim(또는 $EDITOR)으로 열어 여러 줄 본문을 편집
std::string edit_with_nvim(const std::string &initial_text) {
  fs::path temp_path = fs::temp_directory_path() / "archive_note_edit.md";

  {
    std::ofstream out(temp_path);
    out << initial_text;
  }

  const char *env_editor = std::getenv("EDITOR");
  std::string editor = (env_editor && *env_editor) ? env_editor : "nvim";
  std::string cmd = editor + " \"" + temp_path.string() + "\"";

  std::cout << editor << " 실행 중... (저장 후 :wq 로 돌아옵니다)\n";
  int status = std::system(cmd.c_str());

  if (status != 0) {
    std::cout << "편집기가 정상 종료되지 않아 기존 내용을 유지합니다.\n";
    fs::remove(temp_path);
    return initial_text;
  }

  std::ifstream in(temp_path);
  std::ostringstream buffer;
  buffer << in.rdbuf();
  fs::remove(temp_path);

  return trim(buffer.str());
}

json parse_tags(const std::string &line) {
  json tags = json::array();
  std::stringstream ss(line);
  std::string token;
  while (std::getline(ss, token, ',')) {
    token = trim(token);
    if (!token.empty())
      tags.push_back(token);
  }
  return tags;
}

json load_array(const fs::path &path) {
  if (!fs::exists(path) || fs::file_size(path) == 0)
    return json::array();
  std::ifstream in(path);
  if (!in.is_open())
    return json::array();
  try {
    json data;
    in >> data;
    return data.is_array() ? data : json::array();
  } catch (const json::parse_error &) {
    return json::array();
  }
}

void save_array(const fs::path &path, const json &data) {
  fs::create_directories(path.parent_path());
  std::ofstream out(path);
  out << data.dump(2) << '\n';
}

std::string next_id(const json &arr, const std::string &prefix) {
  int max_num = 0;
  for (const auto &item : arr) {
    std::string id = get_str(item, "id");
    if (id.rfind(prefix, 0) == 0 && id.size() > prefix.size()) {
      try {
        int num = std::stoi(id.substr(prefix.size()));
        if (num > max_num)
          max_num = num;
      } catch (...) {
      }
    }
  }
  std::ostringstream oss;
  oss << prefix << std::setw(4) << std::setfill('0') << (max_num + 1);
  return oss.str();
}

std::optional<std::size_t> find_by_id(const json &arr, const std::string &id) {
  for (std::size_t i = 0; i < arr.size(); ++i) {
    if (get_str(arr[i], "id") == id)
      return i;
  }
  return std::nullopt;
}

std::string format_tags(const json &obj) {
  if (!obj.contains("tags") || !obj["tags"].is_array() || obj["tags"].empty()) {
    return "";
  }
  std::string out;
  for (std::size_t i = 0; i < obj["tags"].size(); ++i) {
    if (i > 0)
      out += ", ";
    out += obj["tags"][i].get<std::string>();
  }
  return out;
}

// 재귀적으로 트리 모양 출력 (미리보기 + 태그 + 링크 수 포함)
void print_tree_node(const json &notes, const json &node, int depth) {
  if (depth > 15)
    return; // 순환 참조 안전장치
  for (int i = 0; i < depth; ++i)
    std::cout << "  ";
  if (depth > 0)
    std::cout << "└─ ";

  std::string id = get_str(node, "id");
  std::string level = get_str(node, "level");
  std::string title = get_str(node, "title");
  std::string range = get_str(node, "range");
  std::string body = get_str(node, "body");
  std::string tags = format_tags(node);
  std::size_t link_count = (node.contains("links") && node["links"].is_array())
                               ? node["links"].size()
                               : 0;

  std::cout << "[" << id << "] (" << level << ") " << title;
  if (!range.empty())
    std::cout << " [" << range << "]";
  if (!tags.empty())
    std::cout << " #" << tags;
  if (link_count > 0)
    std::cout << " (링크 " << link_count << ")";
  if (!body.empty())
    std::cout << " — " << utf8_preview(body, 22);
  std::cout << '\n';

  for (const auto &child : notes) {
    if (get_str(child, "parentId") == id) {
      print_tree_node(notes, child, depth + 1);
    }
  }
}

void list_notes_tree(const json &notes) {
  std::cout << "\n=== 노트 트리 (" << notes.size() << "개) ===\n";
  if (notes.empty()) {
    std::cout << "노트가 없습니다.\n";
    return;
  }
  for (const auto &n : notes) {
    std::string parent_id = get_str(n, "parentId");
    if (parent_id.empty() || !find_by_id(notes, parent_id)) {
      print_tree_node(notes, n, 0);
    }
  }
}

void search_notes(const json &notes) {
  std::string q = prompt_line("\n검색어 (ID/제목/범위/태그/본문): ");
  if (q.empty()) {
    list_notes_tree(notes);
    return;
  }
  int count = 0;
  for (const auto &n : notes) {
    if (n.dump().find(q) != std::string::npos) {
      std::string body = get_str(n, "body");
      std::cout << "[" << get_str(n, "id") << "] (" << get_str(n, "level")
                << ") " << get_str(n, "title");
      if (!body.empty())
        std::cout << " — " << utf8_preview(body, 26);
      std::cout << '\n';
      ++count;
    }
  }
  std::cout << "총 " << count << "건 찾았습니다.\n";
}

void print_note_detail(const json &notes, const json &sources,
                       const json &concepts, const json &node) {
  std::string id = get_str(node, "id");
  std::string parent_id = get_str(node, "parentId");
  std::cout << "\n----------------------------------------\n";
  std::cout << "ID: " << id << " | level: " << get_str(node, "level")
            << " | 부모: " << (parent_id.empty() ? "(최상위)" : parent_id)
            << '\n';
  std::cout << "제목: " << get_str(node, "title");
  std::string range = get_str(node, "range");
  if (!range.empty())
    std::cout << " [" << range << "]";
  std::cout << '\n';

  std::string tags = format_tags(node);
  if (!tags.empty())
    std::cout << "태그: " << tags << '\n';

  std::string body = get_str(node, "body");
  std::cout << "본문:\n  " << (body.empty() ? "(비어 있음)" : body) << '\n';

  if (node.contains("links") && node["links"].is_array() &&
      !node["links"].empty()) {
    std::cout << "연결된 링크:\n";
    for (const auto &l : node["links"]) {
      std::string type = get_str(l, "type");
      std::string target = get_str(l, "target");
      std::string locator = get_str(l, "locator");
      std::cout << "  - [" << type << "] " << target;
      if (!locator.empty())
        std::cout << " (" << locator << ")";

      if (type == "source") {
        if (auto si = find_by_id(sources, target)) {
          std::cout << " → " << get_str(sources[*si], "author") << " 『"
                    << get_str(sources[*si], "title") << "』";
        }
      } else if (type == "concept") {
        if (auto ci = find_by_id(concepts, target)) {
          std::cout << " → " << get_str(concepts[*ci], "title");
        }
      }
      std::cout << '\n';
    }
  }

  // 하위 노드 목록
  std::vector<std::string> child_lines;
  for (const auto &c : notes) {
    if (get_str(c, "parentId") == id) {
      child_lines.push_back("[" + get_str(c, "id") + "] " +
                            get_str(c, "title"));
    }
  }
  if (!child_lines.empty()) {
    std::cout << "하위 노드: ";
    for (std::size_t i = 0; i < child_lines.size(); ++i) {
      if (i > 0)
        std::cout << ", ";
      std::cout << child_lines[i];
    }
    std::cout << '\n';
  }
  std::cout << "----------------------------------------\n";
}

void edit_note(json &notes, const json &sources, const json &concepts) {
  std::string id =
      prompt_line("\n조회/수정할 노트 ID (예: n-0001, 2sa-13-1): ");
  auto idx = find_by_id(notes, id);
  if (!idx) {
    std::cout << "해당 ID를 찾을 수 없습니다.\n";
    return;
  }

  while (true) {
    json &item = notes[*idx];
    print_note_detail(notes, sources, concepts, item);
    std::cout
        << "1) 제목 수정  2) 본문 덮어쓰기  3) 본문 덧붙이기  4) 부모 이동\n"
        << "5) 범위 수정  6) 태그 수정      7) 링크 추가      8) 노트 삭제  0) "
           "돌아가기\n";
    std::string choice = prompt_line("선택: ");

    if (choice == "1") {
      std::string title = prompt_line("새 제목: ");
      if (!title.empty()) {
        item["title"] = title;
        save_array(kNotesPath, notes);
        std::cout << "제목이 수정되었습니다.\n";
      }
    } else if (choice == "2") {
      item["body"] = edit_with_nvim(get_str(item, "body"));
      save_array(kNotesPath, notes);
      std::cout << "본문이 저장되었습니다.\n";
    } else if (choice == "3") {
      std::string extra = prompt_line("덧붙일 내용: ");
      if (!extra.empty()) {
        std::string cur = get_str(item, "body");
        item["body"] = cur.empty() ? extra : (cur + "\n" + extra);
        save_array(kNotesPath, notes);
        std::cout << "본문이 덧붙여졌습니다.\n";
      }
    } else if (choice == "4") {
      std::string new_parent = prompt_line("새 부모 ID (최상위면 엔터): ");
      if (!new_parent.empty() && !find_by_id(notes, new_parent)) {
        std::cout << "없는 부모 ID입니다. 먼저 목록에서 ID를 확인하세요.\n";
      } else if (new_parent == id) {
        std::cout << "자기 자신을 부모로 지정할 수 없습니다.\n";
      } else {
        item["parentId"] =
            new_parent.empty() ? json(nullptr) : json(new_parent);
        save_array(kNotesPath, notes);
        std::cout << "이동되었습니다.\n";
      }
    } else if (choice == "5") {
      item["range"] = prompt_line("새 범위 (예: 56-66, 비우면 제거): ");
      save_array(kNotesPath, notes);
      std::cout << "범위가 수정되었습니다.\n";
    } else if (choice == "6") {
      item["tags"] = parse_tags(prompt_line("새 태그 (쉼표 구분): "));
      save_array(kNotesPath, notes);
      std::cout << "태그가 수정되었습니다.\n";
    } else if (choice == "7") {
      std::string type = prompt_line("링크 종류 (word/source/concept/note): ");
      std::string target = prompt_line("대상 ID 또는 코드: ");
      if (!type.empty() && !target.empty()) {
        json link = {{"type", type}, {"target", target}};
        if (type == "source") {
          std::string loc = prompt_line("위치/쪽수 (선택): ");
          if (!loc.empty())
            link["locator"] = loc;
        }
        if (!item.contains("links") || !item["links"].is_array()) {
          item["links"] = json::array();
        }
        item["links"].push_back(link);
        save_array(kNotesPath, notes);
        std::cout << "링크가 추가되었습니다.\n";
      }
    } else if (choice == "8") {
      std::string confirm = prompt_line("정말 이 노트를 삭제할까요? (y/N): ");
      if (confirm == "y" || confirm == "Y") {
        notes.erase(notes.begin() + static_cast<std::ptrdiff_t>(*idx));
        save_array(kNotesPath, notes);
        std::cout << "삭제되었습니다.\n";
        return;
      }
    } else if (choice == "0") {
      break;
    }
  }
}

void add_note(json &notes) {
  std::cout << "\n=== 새 노트 추가 ===\n";
  std::string parent_id =
      prompt_line("부모 ID (최상위면 엔터, 예: bible, book-rom): ");
  if (!parent_id.empty() && !find_by_id(notes, parent_id)) {
    std::cout
        << "없는 부모 ID입니다. 먼저 1) 트리 보기로 ID를 확인해 주세요.\n";
    return;
  }

  std::string id = prompt_line("새 ID (비우면 자동 생성): ");
  if (id.empty()) {
    id = next_id(notes, "n-");
  } else if (find_by_id(notes, id)) {
    std::cout << "이미 존재하는 ID입니다. 다른 ID를 입력하거나 비워 두세요.\n";
    return;
  }

  std::cout << "level 예시: category, book, book_intro, section, passage, "
               "pa_idea, excerpt\n";
  std::string level = prompt_line("level: ");
  std::string title = prompt_line("제목: ");
  if (title.empty()) {
    std::cout << "제목이 비어 있어 취소합니다.\n";
    return;
  }
  std::string range = prompt_line("범위 (선택, 예: 56-66, 13:1): ");
  std::string tags_line = prompt_line("태그 (쉼표 구분): ");
  std::string use_editor =
      prompt_line("nvim으로 여러 줄 본문을 작성할까요? (y/N): ");
  std::string body = (use_editor == "y" || use_editor == "Y")
                         ? edit_with_nvim("")
                         : prompt_line("한 줄 본문 메모 (선택): ");

  notes.push_back(
      {{"id", id},
       {"parentId", parent_id.empty() ? json(nullptr) : json(parent_id)},
       {"level", level.empty() ? "excerpt" : level},
       {"title", title},
       {"range", range},
       {"tags", parse_tags(tags_line)},
       {"body", body},
       {"links", json::array()}});
  save_array(kNotesPath, notes);
  std::cout << "저장 완료! (" << id << ")\n";
}

void list_sources_and_concepts(const json &sources, const json &concepts) {
  std::cout << "\n=== 참고서적 (" << sources.size() << "권) ===\n";
  for (const auto &s : sources) {
    std::cout << "[" << get_str(s, "id") << "] (" << get_str(s, "category")
              << ") " << get_str(s, "author") << " — 『" << get_str(s, "title")
              << "』\n";
  }
  std::cout << "\n=== 개념 사전 (" << concepts.size() << "개) ===\n";
  for (const auto &c : concepts) {
    std::cout << "[" << get_str(c, "id") << "] " << get_str(c, "title") << " — "
              << utf8_preview(get_str(c, "summary"), 28) << '\n';
  }
}

void add_source(json &sources) {
  std::string id = prompt_line("\n서적 ID (비우면 자동 생성): ");
  if (id.empty())
    id = next_id(sources, "src-");
  else if (find_by_id(sources, id)) {
    std::cout << "이미 존재하는 ID입니다.\n";
    return;
  }
  std::string category = prompt_line("분류 (예: 주석, 조직신학, 인문학): ");
  std::string author = prompt_line("저자: ");
  std::string title = prompt_line("책 제목: ");
  if (title.empty())
    return;
  std::string publisher = prompt_line("출판사 (선택): ");
  std::string year_str = prompt_line("출판연도 (선택): ");
  json year_val = nullptr;
  if (!year_str.empty()) {
    try {
      year_val = std::stoi(year_str);
    } catch (...) {
    }
  }
  sources.push_back({{"id", id},
                     {"category", category},
                     {"author", author},
                     {"title", title},
                     {"publisher", publisher},
                     {"year", year_val}});
  save_array(kSourcesPath, sources);
  std::cout << "참고서적 저장 완료! (" << id << ")\n";
}

void add_concept(json &concepts) {
  std::string id = prompt_line("\n개념 ID (비우면 자동 생성): ");
  if (id.empty())
    id = next_id(concepts, "concept-");
  else if (find_by_id(concepts, id)) {
    std::cout << "이미 존재하는 ID입니다.\n";
    return;
  }
  std::string title = prompt_line("개념 이름: ");
  if (title.empty())
    return;
  std::string summary = prompt_line("한 줄 요약: ");
  std::string tags_line = prompt_line("태그 (쉼표 구분): ");
  concepts.push_back({{"id", id},
                      {"title", title},
                      {"summary", summary},
                      {"tags", parse_tags(tags_line)}});
  save_array(kConceptsPath, concepts);
  std::cout << "개념 저장 완료! (" << id << ")\n";
}

int main() {
  json notes = load_array(kNotesPath);
  json sources = load_array(kSourcesPath);
  json concepts = load_array(kConceptsPath);

  while (true) {
    std::cout << "\n=== 성경 연구 아카이브 (CLI) ===\n"
              << "1) 노트 트리 보기 (미리보기 포함)\n"
              << "2) 노트 검색\n"
              << "3) 노트 상세 보기 / 수정 / 삭제\n"
              << "4) 새 노트 추가\n"
              << "5) 참고서적·개념 목록 보기\n"
              << "6) 참고서적 추가 (sources.json)\n"
              << "7) 개념 추가 (concepts.json)\n"
              << "0) 종료\n";

    std::string choice = prompt_line("메뉴 선택: ");
    if (choice == "1")
      list_notes_tree(notes);
    else if (choice == "2")
      search_notes(notes);
    else if (choice == "3")
      edit_note(notes, sources, concepts);
    else if (choice == "4")
      add_note(notes);
    else if (choice == "5")
      list_sources_and_concepts(sources, concepts);
    else if (choice == "6")
      add_source(sources);
    else if (choice == "7")
      add_concept(concepts);
    else if (choice == "0")
      break;
    else
      std::cout << "메뉴 번호를 다시 선택해 주세요.\n";
  }
  return 0;
}
