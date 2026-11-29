#pragma once

#include <memory>
#include <utility>

enum class ESPMode
{
	NotThreadSafe = 0,
	ThreadSafe = 1
};

template <typename T>
class TSharedPtr
{
public:
	TSharedPtr() = default;
	TSharedPtr(std::nullptr_t) {}
	explicit TSharedPtr(std::shared_ptr<T> InPtr) : Ptr(std::move(InPtr)) {}

	template <typename U>
	TSharedPtr(const TSharedPtr<U>& Other) : Ptr(Other.Ptr) {}

	T* Get() const { return Ptr.get(); }
	explicit operator bool() const { return static_cast<bool>(Ptr); }
	T* operator->() const { return Ptr.get(); }

private:
	template <typename U>
	friend class TSharedPtr;

	std::shared_ptr<T> Ptr;
};

template <typename T, ESPMode Mode = ESPMode::ThreadSafe>
class TSharedRef
{
public:
	explicit TSharedRef(std::shared_ptr<T> InPtr) : Ptr(std::move(InPtr)) {}

	T& Get() const { return *Ptr; }
	T* operator->() const { return Ptr.get(); }

private:
	std::shared_ptr<T> Ptr;
};

template <typename T, typename... TArgs>
TSharedPtr<T> MakeShared(TArgs&&... Args)
{
	return TSharedPtr<T>(std::make_shared<T>(std::forward<TArgs>(Args)...));
}
