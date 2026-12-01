// SPDX-License-Identifier: MIT
#include "FileDropFlow.h"
#include "ApplicationServices.h"
#include "ArchiveActions.h"
#include "Common.h"
#include "ExplicitSubmit.h"
#include "FileDrop.h"
#include "ImageConvert.h"
#include "InlineAction.h"
#include "JobSnapshot.h"
#include "MainWindow.h"
#include "OperationQueue.h"
#include "TransferCommand.h"
#include <stdexcept>
#include <algorithm>

namespace Listi {

FileDropFlow::FileDropFlow(InlineAction &actionArea, OperationQueue &queue,
                           BMessenger owner, BMessenger service)
    : actionArea(actionArea), queue(queue), owner(owner), service(service) {}

void FileDropFlow::ForgetImageDrop() {
  imageJob.reset();
  imageFormats.clear();
  probing = false;
  imageQuestion = -1;
}

void FileDropFlow::ProbeNextImage() {
  // Yield the shared translator service between inputs. Cancelled windows
  // cannot submit the next read, or open a late format picker.
  const auto &source = imageJob->sources.at(probeIndex);
  Job one;
  one.sources = {source};
  one.destination = imageJob->destination;
  one.expectedSources.emplace(source, imageJob->expectedSources.at(source));
  one.expectedDestination = imageJob->expectedDestination;
  auto probe = EncodeJob(one, kImageDropProbe);
  RequireJobField(probe.AddInt64("request", serial));
  RequireJobField(probe.AddInt32("index", probeIndex));
  RequireJobField(probe.AddMessenger("replyTo", owner));
  if (service.SendMessage(&probe, (BHandler *)nullptr, 500000) != B_OK)
    throw std::runtime_error("Could not check installed image translators.");
}

void FileDropFlow::ReceiveImageFormats(const BMessage &message) {
  if (message.HasString("error"))
    throw std::runtime_error(message.GetString("error", ""));
  std::vector<ImageOutput> outputs;
  BMessage output;
  for (int32 i = 0; message.FindMessage("output", i, &output) == B_OK; ++i)
    outputs.push_back({uint32_t(output.GetInt32("type", 0)), output.GetString("mime", ""),
                       output.GetString("name", ""), output.GetString("extension", "")});
  if (probeIndex == 0) {
    imageFormats = std::move(outputs);
  } else {
    imageFormats.erase(std::remove_if(imageFormats.begin(), imageFormats.end(), [&](const auto &format) {
      return std::none_of(outputs.begin(), outputs.end(), [&](const auto &other) {
        return format.type == other.type && format.mime == other.mime && format.extension == other.extension;
      });
    }), imageFormats.end());
  }
  if (imageFormats.empty())
    throw std::runtime_error("The installed translators offer no common output format for this selection.");
  if (++probeIndex < imageJob->sources.size()) {
    ProbeNextImage();
    return;
  }
  probing = false;
  actionArea.Close();
  std::vector<std::string> labels;
  for (const auto &format : imageFormats) {
    auto label = format.name + " (." + format.extension + ")";
    if (format.mime == "image/jpeg") label += " · transparency becomes white";
    labels.push_back(std::move(label));
  }
  BMessage accepted(kImageDropConvert);
  RequireJobField(accepted.AddInt64("request", serial));
  const char *copy = imageJob->sources.size() == 1 ? "Copy original instead" : "Copy originals instead";
  actionArea.Ask("", "Convert", accepted, nullptr, InTransferSourceFolder(*imageJob) ? nullptr : copy,
                 nullptr, labels, [this](int32 index, std::string &text) {
    return CheckImagePlan(*imageJob, imageFormats.at(index).extension, &text).empty();
  });
  imageQuestion = actionArea.Ticket();
}

bool FileDropFlow::Handle(const BMessage &message) {
  switch (message.what) {
  case kDrop: {
    if (actionArea.Pending()) {
      queue.ErrorInfo(
          "Finish or cancel the open question before dropping files.");
      break;
    }
    try {
      ++serial;
      missingParent.reset();
      ForgetImageDrop();
      auto job =
          PrepareFileDrop(message, message.GetString("destination", ""), true, &missingLeaf);
      if (!missingLeaf.empty()) {
        BMessage accepted(kDropAccepted);
        RequireJobField(accepted.AddInt64("request", serial));
        const auto path = job.destination + (job.destination == "/" ? "" : "/") + missingLeaf;
        const auto text = "Create this folder and copy " + std::to_string(job.sources.size()) +
                          " item(s) into it? Originals are kept.\n" + path;
        if (actionArea.Ask(text.c_str(), "Create and copy", accepted))
          missingParent = std::move(job);
        break;
      }
      if (job.action == Action::EditArchive) {
        auto prompt = ArchiveActions::ConfirmAddition(job, {});
        actionArea.Ask(prompt.text.String(), prompt.button, prompt.accepted, prompt.outputLeaf.c_str());
        break;
      }
      const bool canConvert = CanProbeImageDrop(job, &job.imageRevisions);
      if (canConvert) imageJob = job;
      const bool sameFolder = InTransferSourceFolder(job);
      auto accepted = EncodeJob(job, kDropAccepted);
      RequireJobField(accepted.AddInt64("request", serial));
      if (sameFolder) {
        if (!canConvert)
          throw std::runtime_error(
              "Drop into a different folder, not the source folder.");
        RequireJobField(accepted.AddBool("convertOnly", true));
        actionArea.Ask(
            job.sources.size() == 1 ? "Convert an image in its current folder. The original is kept." :
                "Convert these images in their current folder. The originals are kept.",
            "Convert here", accepted);
        imageQuestion = actionArea.Ticket();
        break;
      }
      const bool canMove = CanMoveFileDrop(job);
      std::string text =
          "Drop " + std::to_string(job.sources.size()) + " item(s) into:\n" +
          job.destination +
          (!canMove
               ? "\nMove is only available on the same local volume. "
                 "Copy keeps originals."
               : "\nCopy keeps originals. Move removes originals after transfer.");
      actionArea.Ask(text.c_str(), "Copy here", accepted, nullptr,
                      canMove ? "Move here" : nullptr,
                      canConvert ? "Convert here" : nullptr);
      if (canConvert) imageQuestion = actionArea.Ticket();
    } catch (const std::exception &e) {
      PostMainWindowNotice(e.what());
    }
    break;
  }
  case kDropAccepted: {
    if (message.IsSourceRemote() || message.GetInt64("request", -1) != serial)
      break;
    const auto which = message.GetInt32("which", 0);
    if (missingParent) {
      auto parent = std::move(*missingParent);
      missingParent.reset();
      if (which == 1) {
        try {
          queue.Enqueue(CreateFileDropDestination(std::move(parent), missingLeaf));
        } catch (const std::exception &e) {
          PostMainWindowNotice(e.what());
        }
      }
      break;
    }
    if (which == 3 || (which == 1 && message.GetBool("convertOnly", false))) {
      if (!imageJob || probing || !imageFormats.empty()) break;
      if (!actionArea.Ask("Checking installed translators for the dropped images…",
                          nullptr, BMessage())) break;
      imageQuestion = actionArea.Ticket();
      probeIndex = 0;
      probing = true;
      try {
        ProbeNextImage();
      } catch (const std::exception &e) {
        actionArea.Close();
        ForgetImageDrop();
        PostMainWindowNotice(e.what());
      }
    } else if (which == 1 || which == 2) {
      ForgetImageDrop();
      auto job = DecodeSubmittedJob(message, {Action::Copy});
      if (!job)
        break;
      if (which == 2) {
        if (!CanMoveFileDrop(*job))
          break;
        job->action = Action::Move;
      }
      queue.Enqueue(*job);
    }
    break;
  }
  case kInlineClosed:
    if (!message.IsSourceRemote() && imageQuestion >= 0 &&
        message.GetInt64("question", -1) == imageQuestion)
      ForgetImageDrop();
    return false; // The window also restores focus on close.
  case kImageDropOutputs: {
    if (message.IsSourceRemote() || !imageJob || !probing || !actionArea.Pending() ||
        actionArea.Ticket() != imageQuestion || message.GetInt64("request", -1) != serial ||
        message.GetInt32("index", -1) != int32(probeIndex)) break;
    try {
      ReceiveImageFormats(message);
    } catch (const std::exception &e) {
      actionArea.Close();
      ForgetImageDrop();
      PostMainWindowNotice(e.what());
    }
    break;
  }
  case kImageDropConvert: {
    if (message.IsSourceRemote() || !imageJob || probing || imageFormats.empty() ||
        message.GetInt64("request", -1) != serial)
      break;
    auto job = std::move(*imageJob);
    imageJob.reset();
    ++serial;
    if (message.GetInt32("which", 0) == 2) {
      try {
        if (!InTransferSourceFolder(job)) queue.Enqueue(job);
      } catch (const std::exception &e) {
        PostMainWindowNotice(e.what());
      }
      break;
    }
    const auto option = message.GetInt32("option", -1);
    if (message.GetInt32("which", 0) != 1 || option < 0 || size_t(option) >= imageFormats.size()) break;
    const auto &format = imageFormats[option];
    job.action = Action::ConvertImage;
    job.imageFormat = format.type;
    job.imageMime = format.mime;
    job.imageExtension = format.extension;
    queue.Enqueue(job);
    break;
  }
  default:
    return false;
  }
  return true;
}

} // namespace Listi
