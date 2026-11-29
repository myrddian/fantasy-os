; This small module can be interpreted or compiled by the guest seed compiler.
(defun media-schedule-start-effect (frequency)
  (device-call :snd-effect-synth
    (vector 12000 0 32 0 225 120 100 0)
    (vector (vector 0 12000 120 1)
            (vector 70000000 frequency 120 1)
            (vector 180000000 frequency 120 0))
    0))

(defun media-schedule-flip ()
  (device-call :gfx-present))
