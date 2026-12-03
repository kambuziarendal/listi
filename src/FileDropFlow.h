// SPDX-License-Identifier: MIT
#pragma once

#include <Messenger.h>
#include "ImageConvert.h"
#include <optional>

class InlineAction;
class OperationQueue;

namespace Listi {

constexpr uint32 kDropAccepted = 'dacc', kImageDropConvert = 'dcvi';

// Owns the request generation shared by a drop, its inline choices and the
// asynchronous translator probe. One instance per file window.
class FileDropFlow {
public:
  FileDropFlow(InlineAction &, OperationQueue &, BMessenger owner,
               BMessenger service);
  bool Handle(const BMessage &message);

private:
  InlineAction &actionArea;
  OperationQueue &queue;
  BMessenger owner, service;
  void ProbeNextImage();
  void ReceiveImageFormats(const BMessage &);
  void ForgetImageDrop();
  size_t probeIndex = 0;
  int64 imageQuestion = -1;
  bool probing = false;
  std::optional<Job> imageJob;
  std::vector<ImageOutput> imageFormats;
  std::optional<Job> missingParent;
  std::string missingLeaf;
  int64 serial = 0;
};

} // namespace Listi
