# Tracker folder references: receiver routing on Linux

At c334fa61 the unchanged receiver kept two same-named folders distinct and ignored file and missing references. With the add-on (patch digest prefix 4faf16b937fc), the displayed folder reached the first-window request. With an existing window the tab preference controlled the request type. A failed queue post retained no request.

Evidence: blend-tracker-mottak-6212/host.log. The Linux adapter explicitly drained the queue; native Haiku IPC, menu activation and window creation remain untested.
