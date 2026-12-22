#include "SignScreen.h"

#include <memory>

#include "krt/app/Text.h"

namespace fs = std::filesystem;
namespace sig = krt::sig;
using krt::gui::Cell;
using krt::gui::Tone;

namespace signtool {

const char* statusLabel(sig::Status s)
{
	switch (s) {
	case sig::Status::Ok:       return "正常";
	case sig::Status::Broken:   return "破損";
	case sig::Status::Canceled: return "中断";
	default:                    return "エラー";
	}
}

bool readKey(const std::string& file, std::string& text, std::string& err)
{
	if (file.empty()) { err = "--key=<鍵ファイル> を指定してください"; return false; }
	if (!krt::readFile(krt::toPath(file), text)) { err = "鍵ファイルを開けません: " + file; return false; }
	return true;
}

bool saveKeys(const sig::KeyPair& kp, const fs::path& pub, const fs::path& priv, bool overwrite, std::string& err)
{
	std::error_code ec;
	if (!overwrite && (fs::exists(pub, ec) || fs::exists(priv, ec))) {
		err = "鍵ファイルが既にあります (上書きするなら --force)";
		return false;
	}
	if (!krt::writeFile(pub, kp.publicKey) || !krt::writeFile(priv, kp.privateKey)) {
		err = "鍵ファイルを書き込めません";
		return false;
	}
	return true;
}

} // namespace signtool

namespace {

const int kBits[] = { 1024, 2048, 3072, 4096 };

std::vector<std::string> lines(const std::string& s)
{
	std::vector<std::string> out(1);
	for (const char c : s) {
		if (c == '\n') out.emplace_back();
		else if (c != '\r') out.back() += c;
	}
	if (out.back().empty()) out.pop_back();
	return out;
}

} // namespace

SignScreen::SignScreen(const std::string& key)
{
	saveDir_.set(krt::fromPath(krt::selfPath().parent_path()));
	publicName_.set("public.txt");
	privateName_.set("private.txt");
	sign_.key.set(key);
	verify_.key.set(key);
	if (!key.empty()) page_ = Sign;
}

void SignScreen::build(krt::gui::View& v)
{
	const bool idle = !host().jobs().running();
	v.title("キー生成・署名ツール");
	v.tabs("page", { "鍵の生成", "署名", "署名の確認" }, page_, idle);
	if (page_ == Keygen) buildKeygen(v, idle);
	else buildTask(v, idle);
}

void SignScreen::buildKeygen(krt::gui::View& v, bool idle)
{
	const bool has = !keys_.publicKey.empty();
	v.text("署名に使う鍵の組 (公開鍵と秘密鍵) を作ります。公開鍵はゲームやファイル破損チェックツールに組み込み、"
	       "秘密鍵は署名する人だけが持ちます。秘密鍵は外に出さないでください。");
	v.beginRow();
	v.caption("鍵の長さ");
	v.select("bits", { "1024 bit (吉里吉里2 のツールと同じ)", "2048 bit", "3072 bit", "4096 bit" }, bits_, idle);
	v.button("keygen", "鍵を作る", idle, true);
	v.endRow();

	for (const bool pub : { true, false }) {
		v.beginRow();
		v.label(pub ? "公開鍵" : "秘密鍵");
		v.button(pub ? "copyPublic" : "copyPrivate", "コピー", has && idle);
		v.endRow();
		const auto text = std::make_shared<std::vector<std::string>>(lines(pub ? keys_.publicKey : keys_.privateKey));
		v.table(pub ? "publicKey" : "privateKey", { { "" } }, (int)text->size(),
		        [text](int row, int) -> Cell { return { (*text)[(size_t)row] }; });
	}

	v.beginRow();
	v.caption("保存先");
	v.field("saveDir", saveDir_, idle);
	v.button("browseDir", "参照…", idle);
	v.endRow();
	v.beginRow();
	v.caption("ファイル名");
	v.field("publicName", publicName_, idle);
	v.field("privateName", privateName_, idle);
	v.check("overwrite", "上書き", overwrite_, idle);
	v.button("save", "保存", has && idle);
	v.endRow();
	jobStatus(v, done_, status_, tone_);
}

void SignScreen::buildTask(krt::gui::View& v, bool idle)
{
	Task& t = task();
	const bool sign = page_ == Sign;
	v.text(sign ? "選んだファイルに署名します。吉里吉里の exe (署名領域を持つもの) は exe の中へ、それ以外は «ファイル名.sig» へ書きます。"
	            : "署名が正しいかを公開鍵で確かめます。");
	v.beginRow();
	v.caption(sign ? "秘密鍵" : "公開鍵");
	v.field("key", t.key, idle);
	v.button("browseKey", "参照…", idle);
	v.endRow();
	v.beginRow();
	v.caption("対象ファイル");
	v.button("add", "追加…", idle);
	v.button("clear", "クリア", idle && !t.files.empty());
	v.button("run", sign ? "署名する" : "確認する", idle && !t.files.empty() && !t.key.text().empty(), true);
	v.button("cancel", "中断", !idle && !host().jobs().canceling());
	v.endRow();
	jobStatus(v, done_, status_, tone_);
	v.table("files", { krt::gui::pathColumn("ファイル", 3), { "結果", 84 }, { "", 0, false, 2 }, krt::gui::removeColumn(idle) }, t.files.size(),
	        [&t](int row, int col) -> Cell {
		const Entry* e = (size_t)row < t.results.size() ? &t.results[(size_t)row] : nullptr;
		switch (col) {
		case 0:  return { t.files[row] };
		case 1:  return e ? Cell{ e->label, e->tone } : Cell{};
		case 2:  return e ? Cell{ e->message, Tone::Muted } : Cell{};
		default: return { "×" };
		}
	});
}

void SignScreen::generate()
{
	report("");
	done_ = false;
	auto kp = std::make_shared<sig::KeyPair>();
	auto err = std::make_shared<std::string>();
	host().jobs().start(
		[kp, err, bits = kBits[bits_]](krt::Progress& p) {
			p.progress(-1, "鍵を作っています…");
			if (!sig::generateKeyPair(bits, *kp, *err) && err->empty()) *err = "失敗しました";
		},
		[this, kp, err](const krt::JobResult& r) {
			const std::string e = r.ok ? *err : r.error;
			if (!e.empty()) return report("鍵を作れませんでした: " + e, Tone::Bad);
			keys_ = std::move(*kp);
			done_ = true;
			report("鍵を作りました。保存してください。", Tone::Ok);
		});
}

void SignScreen::save()
{
	const fs::path dir = krt::toPath(krt::trim(saveDir_.text()));
	const std::string pubName = krt::trim(publicName_.text()), privName = krt::trim(privateName_.text());
	if (pubName.empty() || privName.empty() || pubName == privName)
		return report("公開鍵と秘密鍵に、別々のファイル名を付けてください。", Tone::Bad);
	const fs::path pub = dir / krt::toPath(pubName), priv = dir / krt::toPath(privName);
	std::error_code ec;
	if (!overwrite_ && (fs::exists(pub, ec) || fs::exists(priv, ec)))
		return report("保存できませんでした: 同じ名前のファイルが既にあります (書き換えるなら «上書き» を付けてください)", Tone::Bad);
	std::string err;
	if (!signtool::saveKeys(keys_, pub, priv, overwrite_, err)) return report("保存できませんでした: " + err, Tone::Bad);
	report("保存しました: " + krt::fromPath(pub) + " / " + krt::fromPath(priv), Tone::Ok);
	// 次の手順で使えるよう、署名・確認の鍵の欄へ入れておく
	sign_.key.set(krt::fromPath(priv));
	verify_.key.set(krt::fromPath(pub));
}

void SignScreen::run()
{
	Task& t = task();
	const bool sign = page_ == Sign;
	t.results.clear();
	done_ = false;
	std::string key, err;
	if (!signtool::readKey(krt::trim(t.key.text()), key, err)) return report(err, Tone::Bad);
	report("");
	auto out = std::make_shared<std::vector<Entry>>();
	host().jobs().start(
		[out, sign, key, files = t.files.all()](krt::Progress& p) {
			for (size_t i = 0; i < files.size() && !p.canceled(); ++i) {
				krt::SubProgress sub(p, (double)i / files.size(), 1.0 / files.size(), files[i]);
				sub.progress(0, "");
				if (sign) {
					const auto r = sig::signFile(krt::toPath(files[i]), key, &sub);
					out->push_back(r.ok ? Entry{ "署名した", r.embedded ? "exe に埋め込み" : r.written, Tone::Ok }
					                    : Entry{ "失敗", r.message, Tone::Bad });
				} else {
					const auto r = sig::verifyFile(krt::toPath(files[i]), key, &sub);
					out->push_back({ signtool::statusLabel(r.status), r.message,
					                 r.status == sig::Status::Ok ? Tone::Ok : r.status == sig::Status::Broken ? Tone::Bad : Tone::Warn });
				}
			}
		},
		[this, &t, out](const krt::JobResult& r) {
			t.results = std::move(*out);
			if (!r.ok) return report("失敗しました: " + r.error, Tone::Bad);
			if (r.canceled) return report("中断しました", Tone::Warn);
			done_ = true;
			size_t good = 0;
			for (const auto& e : t.results) good += e.tone == Tone::Ok;
			const size_t bad = t.results.size() - good;
			report("成功 " + std::to_string(good) + (bad ? " / 問題あり " + std::to_string(bad) : ""), bad ? Tone::Bad : Tone::Ok);
		});
}

void SignScreen::press(const std::string& id)
{
	Task& t = task();
	if (id == "keygen") generate();
	else if (id == "save") save();
	else if (id == "browseDir") host().pickFolder("saveDir", saveDir_.text());
	else if (id == "copyPublic" || id == "copyPrivate") {
		const bool ok = host().copyText(id == "copyPublic" ? keys_.publicKey : keys_.privateKey);
		report(!ok ? "クリップボードにコピーできませんでした。" : id == "copyPublic" ? "公開鍵をコピーしました。" : "秘密鍵をコピーしました。");
	}
	else if (id == "browseKey") host().pickFile("key", t.key.text());
	else if (id == "add") host().pickFile("files", t.files.last(), true);
	else if (id == "clear") { t.files.clear(); t.results.clear(); report(""); done_ = false; }
	else if (id == "run") run();
	else if (id == "cancel") host().jobs().cancel();
}

void SignScreen::changed(const std::string& id)
{
	if (id != "page") return;
	report("");
	done_ = false;
}

void SignScreen::cell(const std::string&, int row, int, int)
{
	Task& t = task();
	t.files.remove(row);
	if ((size_t)row < t.results.size()) t.results.erase(t.results.begin() + row);
}

void SignScreen::picked(const std::string& id, const std::vector<std::string>& paths)
{
	if (host().jobs().running()) return;
	if (id == "saveDir") saveDir_.set(paths[0]);
	else if (id == "key") task().key.set(paths[0]);
	else task().files.add(paths);
}

void SignScreen::dropped(const std::string& path)
{
	if (host().jobs().running() || page_ == Keygen) return;
	std::error_code ec;
	if (fs::is_regular_file(krt::toPath(path), ec)) task().files.add({ path });
}
