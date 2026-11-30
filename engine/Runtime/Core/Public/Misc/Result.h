#pragma once

#include "Misc/Assert.h"

#include <string>
#include <type_traits>
#include <utility>
#include <variant>

namespace Ant
{
    template <typename TValue, typename TError>
    class Result final
    {
        struct SuccessInPlaceTag final
        {
        };

        struct FailureInPlaceTag final
        {
        };

    public:
        static Result Success(TValue value)
        {
            return Result(std::in_place_index<0>, std::move(value));
        }

        static Result Failure(TError error)
        {
            return Result(std::in_place_index<1>, std::move(error));
        }

        template <typename... TArgs>
        static Result SuccessInPlace(TArgs&&... args)
        {
            return Result(
                SuccessInPlaceTag{},
                std::forward<TArgs>(args)...);
        }

        template <typename... TArgs>
        static Result FailureInPlace(TArgs&&... args)
        {
            return Result(
                FailureInPlaceTag{},
                std::forward<TArgs>(args)...);
        }

        [[nodiscard]] bool HasValue() const noexcept { return m_Storage.index() == 0; }
        [[nodiscard]] explicit operator bool() const noexcept { return HasValue(); }

        [[nodiscard]] TValue& GetValue()
        {
            ANT_CHECKF(HasValue(), "Result does not contain a value");
            return std::get<0>(m_Storage);
        }

        [[nodiscard]] const TValue& GetValue() const
        {
            ANT_CHECKF(HasValue(), "Result does not contain a value");
            return std::get<0>(m_Storage);
        }

        [[nodiscard]] TError& GetError()
        {
            ANT_CHECKF(!HasValue(), "Result does not contain an error");
            return std::get<1>(m_Storage);
        }

        [[nodiscard]] const TError& GetError() const
        {
            ANT_CHECKF(!HasValue(), "Result does not contain an error");
            return std::get<1>(m_Storage);
        }

    private:
        template <typename TTag, typename TArg>
            requires (!std::is_same_v<
                std::remove_cvref_t<TTag>,
                SuccessInPlaceTag> &&
                !std::is_same_v<
                    std::remove_cvref_t<TTag>,
                    FailureInPlaceTag>)
        explicit Result(TTag tag, TArg&& arg)
            : m_Storage(tag, std::forward<TArg>(arg))
        {
        }

        template <typename... TArgs>
        explicit Result(SuccessInPlaceTag, TArgs&&... args)
            : m_Storage(
                  std::in_place_index<0>,
                  std::forward<TArgs>(args)...)
        {
        }


        template <typename... TArgs>
        explicit Result(FailureInPlaceTag, TArgs&&... args)
            : m_Storage(
                  std::in_place_index<1>,
                  std::forward<TArgs>(args)...)
        {
        }

        std::variant<TValue, TError> m_Storage;
    };

    template <typename TError>
    class Result<void, TError> final
    {
        struct FailureInPlaceTag final
        {
        };

    public:
        static Result Success()
        {
            return Result(std::in_place_index<0>);
        }

        static Result Failure(TError error)
        {
            return Result(std::in_place_index<1>, std::move(error));
        }

        template <typename... TArgs>
        static Result FailureInPlace(TArgs&&... args)
        {
            return Result(
                FailureInPlaceTag{},
                std::forward<TArgs>(args)...);
        }

        [[nodiscard]] bool HasValue() const noexcept { return m_Storage.index() == 0; }
        [[nodiscard]] explicit operator bool() const noexcept { return HasValue(); }

        [[nodiscard]] TError& GetError()
        {
            ANT_CHECKF(!HasValue(), "Result does not contain an error");
            return std::get<1>(m_Storage);
        }

        [[nodiscard]] const TError& GetError() const
        {
            ANT_CHECKF(!HasValue(), "Result does not contain an error");
            return std::get<1>(m_Storage);
        }

    private:
        struct Empty final
        {
        };

        explicit Result(std::in_place_index_t<0> tag)
            : m_Storage(tag)
        {
        }

        explicit Result(std::in_place_index_t<1> tag, TError error)
            : m_Storage(tag, std::move(error))
        {
        }

        template <typename... TArgs>
        explicit Result(FailureInPlaceTag, TArgs&&... args)
            : m_Storage(
                  std::in_place_index<1>,
                  std::forward<TArgs>(args)...)
        {
        }

        std::variant<Empty, TError> m_Storage;
    };

    template <typename TValue, typename TError>
    [[nodiscard]] Result<TValue, TError> Success(TValue value)
    {
        return Result<TValue, TError>::Success(std::move(value));
    }

    template <typename TValue, typename TError>
    [[nodiscard]] Result<TValue, TError> Failure(TError error)
    {
        return Result<TValue, TError>::Failure(std::move(error));
    }

    class Status final
    {
    public:
        static Status Success();
        static Status Failure(std::string message);

        [[nodiscard]] bool HasValue() const noexcept;
        [[nodiscard]] explicit operator bool() const noexcept;
        [[nodiscard]] const std::string& GetError() const noexcept;

    private:
        bool m_bSuccess = true;
        std::string m_Error;
    };

    inline Status Status::Success()
    {
        return Status{};
    }

    inline Status Status::Failure(std::string message)
    {
        Status status;
        status.m_bSuccess = false;
        status.m_Error = std::move(message);
        return status;
    }

    inline bool Status::HasValue() const noexcept
    {
        return m_bSuccess;
    }

    inline Status::operator bool() const noexcept
    {
        return HasValue();
    }

    inline const std::string& Status::GetError() const noexcept
    {
        return m_Error;
    }
}
