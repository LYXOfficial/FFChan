#include "services/codeshot/CodeShotInternal.h"

namespace FFChan {
namespace codeshot {

namespace {

QStringList words(const char *text) { return QString::fromLatin1(text).split(QLatin1Char(' '), Qt::SkipEmptyParts); }

LangDef baseLang(const char *id, const char *name, const char *keywords, const char *types = "",
                 const char *constants = "") {
  LangDef lang;
  lang.id = QString::fromLatin1(id);
  lang.name = QString::fromLatin1(name);
  lang.keywords = words(keywords);
  lang.types = words(types);
  lang.constants = words(constants);
  lang.lineComment = QStringLiteral("//");
  lang.blockStart = QStringLiteral("/*");
  lang.blockEnd = QStringLiteral("*/");
  lang.quotes = {QStringLiteral("\""), QStringLiteral("'")};
  return lang;
}

QVector<LangDef> buildLanguages() {
  QVector<LangDef> out;

  {
    LangDef l = baseLang("cpp", "C++",
                         "alignas alignof asm auto break case catch class compl concept const "
                         "consteval constexpr constinit const_cast continue co_await co_return "
                         "co_yield decltype default delete do dynamic_cast else enum explicit "
                         "export extern for friend goto if inline mutable namespace new noexcept "
                         "not operator or override private protected public register "
                         "reinterpret_cast requires return sizeof static static_assert "
                         "static_cast struct switch template this thread_local throw try "
                         "typedef typeid typename union using virtual volatile while",
                         "bool char char8_t char16_t char32_t double float int long short signed "
                         "unsigned void wchar_t size_t ptrdiff_t int8_t int16_t int32_t int64_t "
                         "uint8_t uint16_t uint32_t uint64_t std string vector map unordered_map "
                         "set unique_ptr shared_ptr optional variant QString QColor QImage "
                         "QPainter QList QVector QVariant QObject qreal",
                         "true false nullptr NULL");
    l.hashPreproc = true;
    out.append(l);
  }

  {
    LangDef l = baseLang("c", "C",
                         "auto break case const continue default do else enum extern for goto "
                         "if inline register restrict return sizeof static struct switch "
                         "typedef union volatile while",
                         "bool char double float int long short signed unsigned void size_t "
                         "ptrdiff_t int8_t int16_t int32_t int64_t uint8_t uint16_t uint32_t "
                         "uint64_t FILE",
                         "true false NULL");
    l.hashPreproc = true;
    out.append(l);
  }

  {
    LangDef l = baseLang("python", "Python",
                         "and as assert async await break class continue def del elif else "
                         "except finally for from global if import in is lambda nonlocal not or "
                         "pass raise return try while with yield match case",
                         "bool bytes complex dict float frozenset int list object range set str "
                         "tuple type enumerate len map filter zip open print isinstance super "
                         "self cls",
                         "True False None");
    l.lineComment = QStringLiteral("#");
    l.blockStart.clear();
    l.blockEnd.clear();
    l.tripleQuotes = true;
    out.append(l);
  }

  {
    LangDef l = baseLang("javascript", "JavaScript",
                         "async await break case catch class const continue debugger default "
                         "delete do else export extends finally for from function get if import "
                         "in instanceof let new of return set static super switch this throw try "
                         "typeof var void while with yield",
                         "Array Boolean Date Error Function JSON Map Math Number Object Promise "
                         "Proxy Reflect RegExp Set String Symbol WeakMap WeakSet console document "
                         "window",
                         "true false null undefined NaN Infinity");
    l.quotes = {QStringLiteral("\""), QStringLiteral("'"), QStringLiteral("`")};
    out.append(l);
  }

  {
    LangDef l = baseLang("typescript", "TypeScript",
                         "abstract any as asserts async await break case catch class const "
                         "constructor continue declare default delete do else enum export "
                         "extends finally for from function get if implements import in infer "
                         "instanceof interface is keyof let module namespace never new of "
                         "override private protected public readonly require return satisfies set "
                         "static super switch this throw try type typeof undefined unique unknown "
                         "var void while with yield",
                         "Array Boolean Date Error Function JSON Map Math Number Object Promise "
                         "Record Set String Symbol Tuple console document window",
                         "true false null undefined NaN Infinity");
    l.quotes = {QStringLiteral("\""), QStringLiteral("'"), QStringLiteral("`")};
    l.atDecorator = true;
    out.append(l);
  }

  {
    LangDef l = baseLang("java", "Java",
                         "abstract assert break case catch class const continue default do else "
                         "enum extends final finally for goto if implements import instanceof "
                         "interface native new package private protected public record return "
                         "sealed static strictfp super switch synchronized this throw throws "
                         "transient try var volatile while yield permits",
                         "boolean byte char double float int long short void String Object List "
                         "Map Set Integer Double Boolean Long",
                         "true false null");
    l.atDecorator = true;
    out.append(l);
  }

  {
    LangDef l = baseLang("csharp", "C#",
                         "abstract as base break case catch checked class const continue default "
                         "delegate do else enum event explicit extern finally fixed for foreach "
                         "goto if implicit in interface internal is lock namespace new operator "
                         "out override params private protected public readonly ref return sealed "
                         "sizeof stackalloc static struct switch this throw try typeof unchecked "
                         "unsafe using virtual volatile while async await dynamic get init record "
                         "set",
                         "bool byte char decimal double float int long object sbyte short string "
                         "uint ulong ushort void var Task List Dictionary IEnumerable",
                         "true false null");
    l.hashPreproc = true;
    out.append(l);
  }

  {
    LangDef l = baseLang("go", "Go",
                         "break case chan const continue default defer else fallthrough for func "
                         "go goto if import interface map package range return select struct "
                         "switch type var",
                         "bool byte complex64 complex128 error float32 float64 int int8 int16 "
                         "int32 int64 rune string uint uint8 uint16 uint32 uint64 uintptr any",
                         "true false nil iota");
    l.quotes = {QStringLiteral("\""), QStringLiteral("'"), QStringLiteral("`")};
    out.append(l);
  }

  {
    LangDef l = baseLang("rust", "Rust",
                         "as async await break const continue crate dyn else enum extern fn for "
                         "if impl in let loop match mod move mut pub ref return self Self static "
                         "struct super trait type unsafe use where while",
                         "bool char f32 f64 i8 i16 i32 i64 i128 isize str String u8 u16 u32 u64 "
                         "u128 usize Vec Option Result Box Rc Arc",
                         "true false None Some Ok Err");
    out.append(l);
  }

  {
    LangDef l = baseLang("kotlin", "Kotlin",
                         "as break class continue do else false for fun if in interface is null "
                         "object package return super this throw true try typealias typeof val "
                         "var when while by catch constructor delegate dynamic field file finally "
                         "get import init param property receiver set setparam where actual "
                         "abstract annotation companion const crossinline data enum expect "
                         "external final infix inline inner internal lateinit noinline open "
                         "operator out override private protected public reified sealed suspend "
                         "tailrec vararg",
                         "Any Boolean Byte Char Double Float Int Long Nothing Short String Unit "
                         "List Map Set",
                         "");
    l.atDecorator = true;
    out.append(l);
  }

  {
    LangDef l = baseLang("swift", "Swift",
                         "associatedtype class deinit enum extension fileprivate func import init "
                         "inout internal let open operator private protocol public rethrows static "
                         "struct subscript typealias var break case continue default defer do else "
                         "fallthrough for guard if in repeat return switch where while as Any "
                         "catch false is nil super self Self throw throws true try",
                         "Bool Double Float Int String Array Dictionary Set Optional Result", "");
    l.atDecorator = true;
    out.append(l);
  }

  {
    LangDef l = baseLang("php", "PHP",
                         "abstract and array as break callable case catch class clone const "
                         "continue declare default do echo else elseif empty enddeclare endfor "
                         "endforeach endif endswitch endwhile eval exit extends final finally fn "
                         "for foreach function global goto if implements include include_once "
                         "instanceof insteadof interface isset list match namespace new or print "
                         "private protected public readonly require require_once return static "
                         "switch throw trait try unset use var while xor yield",
                         "bool int float string array object mixed void", "true false null");
    l.lineComment = QStringLiteral("//");
    l.dollarVars = true;
    out.append(l);
  }

  {
    LangDef l = baseLang("ruby", "Ruby",
                         "alias and begin break case class def defined do else elsif end ensure "
                         "false for if in module next nil not or redo rescue retry return self "
                         "super then true undef unless until when while yield require "
                         "attr_accessor attr_reader attr_writer",
                         "Array Hash String Integer Float Symbol Proc Range Struct", "");
    l.lineComment = QStringLiteral("#");
    l.blockStart.clear();
    l.blockEnd.clear();
    out.append(l);
  }

  {
    LangDef l = baseLang("html", "HTML", "", "", "");
    l.lineComment.clear();
    l.blockStart = QStringLiteral("<!--");
    l.blockEnd = QStringLiteral("-->");
    l.quotes = {QStringLiteral("\""), QStringLiteral("'")};
    l.markup = true;
    out.append(l);
  }

  {
    LangDef l = baseLang("xml", "XML", "", "", "");
    l.lineComment.clear();
    l.blockStart = QStringLiteral("<!--");
    l.blockEnd = QStringLiteral("-->");
    l.quotes = {QStringLiteral("\""), QStringLiteral("'")};
    l.markup = true;
    out.append(l);
  }

  {
    LangDef l = baseLang("css", "CSS",
                         "media import supports keyframes font-face charset namespace page layer "
                         "container",
                         "px em rem vh vw percent fr", "none auto inherit initial unset");
    // SCSS/SASS/LESS share the CSS lexer and additionally support // comments,
    // $variables and @mixin/@include directives.
    l.lineComment = QStringLiteral("//");
    l.blockStart = QStringLiteral("/*");
    l.blockEnd = QStringLiteral("*/");
    l.atDecorator = true;
    l.cssProps = true;
    l.css = true;
    l.dollarVars = true;
    out.append(l);
  }

  {
    LangDef l = baseLang("json", "JSON", "", "", "true false null");
    l.lineComment.clear();
    l.blockStart.clear();
    l.blockEnd.clear();
    l.quotes = {QStringLiteral("\"")};
    l.jsonKeys = true;
    out.append(l);
  }

  {
    LangDef l = baseLang("yaml", "YAML", "", "", "true false null yes no on off");
    l.lineComment = QStringLiteral("#");
    l.blockStart.clear();
    l.blockEnd.clear();
    l.yamlKeys = true;
    out.append(l);
  }

  {
    LangDef l = baseLang("shell", "Shell",
                         "if then else elif fi case esac for while until do done in function "
                         "select time coproc break continue return exit export local readonly "
                         "declare typeset unset shift source alias echo printf read cd pwd test",
                         "", "true false");
    l.lineComment = QStringLiteral("#");
    l.blockStart.clear();
    l.blockEnd.clear();
    l.dollarVars = true;
    out.append(l);
  }

  {
    LangDef l = baseLang("sql", "SQL",
                         "select from where insert into values update set delete create table "
                         "alter drop index view join inner left right full outer on group by "
                         "order having limit offset union all distinct as and or not null is like "
                         "between exists in case when then else end primary key foreign references "
                         "default constraint unique",
                         "int integer varchar text char date datetime timestamp boolean numeric "
                         "decimal float double serial bigint",
                         "null true false");
    l.lineComment = QStringLiteral("--");
    l.blockStart = QStringLiteral("/*");
    l.blockEnd = QStringLiteral("*/");
    l.quotes = {QStringLiteral("'"), QStringLiteral("\"")};
    l.caseInsensitive = true;
    out.append(l);
  }

  {
    LangDef l = baseLang("markdown", "Markdown", "", "", "");
    l.lineComment.clear();
    l.blockStart.clear();
    l.blockEnd.clear();
    l.markdown = true;
    out.append(l);
  }

  {
    // TOML: # comments, [table] headers, key = value pairs and multi-line
    // basic/literal strings.
    LangDef l = baseLang("toml", "TOML", "", "", "true false");
    l.lineComment = QStringLiteral("#");
    l.blockStart.clear();
    l.blockEnd.clear();
    l.tripleQuotes = true;
    l.tomlKeys = true;
    l.iniSections = true; // [table] headers share the INI section syntax
    out.append(l);
  }

  {
    // CMake: # comments, case-insensitive commands, ${VAR} variables.
    LangDef l = baseLang("cmake", "CMake",
                         "if elseif else endif foreach endforeach while endwhile function "
                         "endfunction macro endmacro return include set unset list string "
                         "message option project cmake_minimum_required cmake_policy "
                         "add_executable add_library add_custom_target add_custom_command "
                         "add_subdirectory target_link_libraries target_include_directories "
                         "target_compile_definitions target_compile_options "
                         "target_compile_features target_sources install find_package "
                         "find_library find_path find_program file configure_file "
                         "set_target_properties get_filename_component math");
    l.lineComment = QStringLiteral("#");
    l.blockStart.clear();
    l.blockEnd.clear();
    l.dollarVars = true;
    l.caseInsensitive = true;
    out.append(l);
  }

  {
    // Dockerfile: # comments, instruction keywords and $VARIABLES.
    LangDef l = baseLang("dockerfile", "Dockerfile",
                         "from run cmd label maintainer expose env add copy entrypoint volume "
                         "user workdir arg onbuild stopsignal healthcheck shell as",
                         "", "true false");
    l.lineComment = QStringLiteral("#");
    l.blockStart.clear();
    l.blockEnd.clear();
    l.dollarVars = true;
    l.caseInsensitive = true;
    out.append(l);
  }

  {
    // INI/CFG/ENV: '#' and ';' comments, [sections] and key = value pairs.
    LangDef l = baseLang("ini", "INI", "", "", "true false yes no on off");
    l.lineComment = QStringLiteral("#");
    l.altLineComment = QStringLiteral(";");
    l.blockStart.clear();
    l.blockEnd.clear();
    l.iniKeys = true;
    l.iniSections = true;
    out.append(l);
  }

  {
    // Makefile: # comments, targets before ':' and $(VAR)/$@ references.
    LangDef l = baseLang("makefile", "Makefile",
                         "ifeq ifneq ifdef ifndef else endif include -include export unexport "
                         "define endef vpath override");
    l.lineComment = QStringLiteral("#");
    l.blockStart.clear();
    l.blockEnd.clear();
    l.dollarVars = true;
    l.makefileTargets = true;
    out.append(l);
  }

  {
    // PowerShell: # comments, <# #> blocks, case-insensitive keywords and $vars.
    LangDef l = baseLang("powershell", "PowerShell",
                         "begin break catch class continue data define do dynamicparam else "
                         "elseif end exit filter finally for foreach from function hidden if in "
                         "param process return switch throw trap try until using var while "
                         "workflow",
                         "string int bool array hashtable psobject", "true false null");
    l.lineComment = QStringLiteral("#");
    l.blockStart = QStringLiteral("<#");
    l.blockEnd = QStringLiteral("#>");
    l.dollarVars = true;
    l.caseInsensitive = true;
    out.append(l);
  }

  {
    LangDef l = baseLang("plain", "Plain Text", "", "", "");
    l.lineComment.clear();
    l.blockStart.clear();
    l.blockEnd.clear();
    l.quotes.clear();
    out.append(l);
  }

  return out;
}

} // namespace

const QVector<LangDef> &allLanguages() {
  static const QVector<LangDef> languages = buildLanguages();
  return languages;
}

const LangDef &languageById(const QString &id) {
  const QVector<LangDef> &languages = allLanguages();
  for (const LangDef &lang : languages) {
    if (lang.id == id)
      return lang;
  }
  for (const LangDef &lang : languages) {
    if (lang.id == QStringLiteral("plain"))
      return lang;
  }
  return languages.first();
}

} // namespace codeshot
} // namespace FFChan
