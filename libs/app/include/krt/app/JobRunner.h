//---------------------------------------------------------------------------
// JobRunner — 画面から長い処理を 1 つずつ別スレッドで回す
//
//   auto rep = std::make_shared<Report>();
//   jobs.start([=](Progress& p) { *rep = run(root, p); },
//              [=](const JobResult& r) { ... });       // 終わったあと。メインスレッドで呼ばれる
//
// 処理の中から画面の状態に触らないこと。結果は上のように共有の入れ物へ書き、
// 終わったあとの関数 (poll() から呼ばれる) で受け取る。
//---------------------------------------------------------------------------
#pragma once
#include <atomic>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include "krt/app/Progress.h"

namespace krt {

struct JobResult {
	bool        ok = false;        ///< 例外を出さずに終わった (中断を含む)
	bool        canceled = false;  ///< 中断を求められていた
	std::string error;             ///< 例外の内容
};

class JobRunner {
public:
	using Work = std::function<void(Progress&)>;
	using Done = std::function<void(const JobResult&)>;

	JobRunner() = default;
	/// 動いていれば中断を求めて待つ (done は呼ばない)
	~JobRunner();
	JobRunner(const JobRunner&) = delete;
	JobRunner& operator=(const JobRunner&) = delete;

	/// 処理を始める。既に動いていれば false
	bool start(Work work, Done done);
	void cancel() { cancel_ = true; }
	bool canceling() const { return running_ && cancel_; }
	/// start してから done を呼ぶまで true
	bool running() const { return running_; }

	/// メインスレッドから繰り返し呼ぶ。処理が終わっていれば done を呼んで true
	bool poll();

	/// 進み具合 (0..1。不明なら負) と説明
	void progress(double& ratio, std::string& message) const;

private:
	class Sink;

	mutable std::mutex mu_;
	std::thread        thread_;
	std::atomic<bool>  cancel_{false};
	std::atomic<bool>  finished_{false};
	bool               running_ = false;   // メインスレッドだけが触る
	double             ratio_ = -1.0;
	std::string        message_;
	JobResult          result_;
	Done               done_;
};

} // namespace krt
