# Concurrent subtitle saves on Linux

At c334fa61, two processes saved different text for the same video. NO and no resolved to Film.no.vtt: one create failed with File exists, and the winner's bytes survived unchanged. With no and en both creates succeeded and both files matched their respective inputs. No fix required. Neither Haiku BFS nor the GUI was tested.
