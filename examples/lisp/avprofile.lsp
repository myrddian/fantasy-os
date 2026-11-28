; Let the profiled worker wait on the same edge schedule as the MOD tracker.
(defun av-sound-wait ()
  (unless (device-call :snd-await)
    (%sleep 10)))
