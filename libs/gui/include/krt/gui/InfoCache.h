//---------------------------------------------------------------------------
// InfoCache — 一覧のファイルの情報を別スレッドで読んで覚えておく
//
// 読んでいる間にファイルが足されてもよい (終わったら続きを読む)。ほかの処理が
// 動いているときは何もしないので、処理のあとにもう一度 load を呼ぶこと。
//---------------------------------------------------------------------------
#pragma once
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "krt/gui/FileList.h"
#include "krt/gui/Screen.h"

namespace krt::gui {

template <class T> class InfoCache {
public:
	using Read = std::function<T(const std::string& file)>;   ///< 別スレッドで呼ばれる

	void load(Host& host, const FileList& files, Read read)
	{
		if (host.jobs().running()) return;
		std::vector<std::string> todo;
		for (const auto& f : files.all())
			if (!map_.count(f)) todo.push_back(f);
		if (todo.empty()) return;
		auto out = std::make_shared<std::map<std::string, T>>();
		loading_ = host.jobs().start(
			[out, todo, read](Progress& p) {
				for (size_t i = 0; i < todo.size() && !p.canceled(); ++i) {
					p.progress((double)i / todo.size(), "調べています: " + todo[i]);
					(*out)[todo[i]] = read(todo[i]);
				}
			},
			[this, &host, &files, read, out](const JobResult& r) {
				loading_ = false;
				for (auto& [k, v] : *out) map_[k] = std::move(v);
				if (r.ok && !r.canceled) load(host, files, read);
			});
	}
	/// まだ読んでいなければ nullptr
	const T* find(const std::string& file) const
	{
		const auto it = map_.find(file);
		return it == map_.end() ? nullptr : &it->second;
	}
	void clear() { map_.clear(); }
	/// 情報を読んでいる途中 (画面の操作は止めなくてよい)
	bool loading() const { return loading_; }

private:
	std::map<std::string, T> map_;
	bool                     loading_ = false;
};

} // namespace krt::gui
