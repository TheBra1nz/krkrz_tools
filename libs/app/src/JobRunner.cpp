#include "krt/app/JobRunner.h"

#include <exception>

namespace krt {

// 処理側へ渡す Progress の実装 (別スレッドから呼ばれる)
class JobRunner::Sink : public Progress {
public:
	explicit Sink(JobRunner& r) : r_(r) {}
	void progress(double ratio, const std::string& message) override
	{
		std::lock_guard<std::mutex> lk(r_.mu_);
		r_.ratio_ = ratio;
		r_.message_ = message;
	}
	void log(const std::string&) override {}   // 結果は処理の結果から表示する
	bool canceled() const override { return r_.cancel_; }

private:
	JobRunner& r_;
};

JobRunner::~JobRunner()
{
	cancel_ = true;
	if (thread_.joinable()) thread_.join();
}

bool JobRunner::start(Work work, Done done)
{
	if (running_) return false;
	{
		std::lock_guard<std::mutex> lk(mu_);
		ratio_ = -1.0;
		message_.clear();
	}
	result_ = JobResult();
	done_ = std::move(done);
	cancel_ = false;
	finished_ = false;
	running_ = true;
	thread_ = std::thread([this, work = std::move(work)]() {
		Sink sink(*this);
		try {
			work(sink);
			result_.ok = true;
		} catch (const std::exception& e) {
			result_.error = e.what();
		} catch (...) {
			result_.error = "unknown error";
		}
		finished_ = true;   // これより後は result_ に触らない (poll が読む)
	});
	return true;
}

bool JobRunner::poll()
{
	if (!running_ || !finished_) return false;
	thread_.join();
	running_ = false;
	result_.canceled = cancel_;
	// done の中から次の処理を始められるように、手元へ移してから呼ぶ
	Done done = std::move(done_);
	done_ = nullptr;
	const JobResult r = result_;
	if (done) done(r);
	return true;
}

void JobRunner::progress(double& ratio, std::string& message) const
{
	std::lock_guard<std::mutex> lk(mu_);
	ratio = ratio_;
	message = message_;
}

} // namespace krt
