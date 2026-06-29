#pragma once
#include <curl/curl.h>

#include <memory>

namespace greenseer {
namespace detail {
struct CurlDeleter {
  void operator()(CURL *p) noexcept {
    if (p != nullptr) {
      curl_easy_cleanup(p);
    }
  }
};
}  // namespace detail
using UniquePtrCurl = std::unique_ptr<CURL, detail::CurlDeleter>;
}  // namespace greenseer