#pragma once
namespace Engine::Thread
{
	class JobQueue
	{
	public:

		void Push(Job* a_pJob);

		bool TryPop(Job*& a_pOutJob);
		bool TrySteal(Job*& a_pOutJob);

		/// <summary>待っているスレッドが代わりに回してよいもの(Job::isHelpable)だけを前から探して取る</summary>
		bool TryStealHelpable(Job*& a_pOutJob);

	private:
		std::deque<Job*> m_jobs = {};		// タスク
		mutable std::mutex m_mutex;
	};
}