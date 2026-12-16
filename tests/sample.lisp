;;; expect 11
(in-package :foo)                        ; 1
#| block
   comment |#
(defun f (x &optional (y 2))             ; 1
  "Docstring"
  (declare (fixnum x))                   ; 0
  (let ((a (+ x 1)) b)                   ; let 1 + (+ x 1) 1
    (cond ((> a 2) (print a))            ; cond 1 + (> a 2) + (print a) = 3
          (t (list 'a '(b c) #\( `(,a ,(g b)))))))  ; list 1, (g b) 1 = 2
(defvar *v* (make-hash-table))           ; 2
