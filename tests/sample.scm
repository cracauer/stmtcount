;;; Expected total: 40
(define-module (foo bar)                        ; 1
  #:export (f))
#| block #| nested |#
   comment |#
#;(this (is not) code)
(import (scheme base))                          ; 1
(define x '(1 2 (3)))                           ; 1
(define (f a . rest)                            ; 1
  (let loop ((i 0) (n (length rest)))           ; 2 (let, length)
    (cond ((> i n) (list #\( #\) #\;))          ; 3 (cond, >, list)
          ((assv i '((1 . 2))) => cdr)          ; 1
          (else (loop (+ i 1) n)))))            ; 2 (loop, +)
(define g (lambda (a b) (* a b)))               ; 3 (define, lambda, *)
(define-syntax swap!                            ; 1
  (syntax-rules ()                              ; 1 (the rules are data)
    ((_ a b) (let ((t a)) (set! a b)))))
(define-record-type point (make-point x) point? (x px)) ; 1
(define v #(1 (2) 3))                           ; 1
(define w #u8(1 2))                             ; 1
(define q `(a ,(f 1) (b ,@(g 2))))              ; 3 (define, f, g)
(let* ([a (f 1)] [b 2]) #t)                     ; 2 (let*, f)
(do ((i 0 (+ i 1))) ((= i 3) (g i)) (f i))      ; 5 (do, +, =, g, f)
(case (f 1) ((1 2) (g)) (else #f))              ; 3 (case, f, g)
(define h (case-lambda ((a) (f a)) ((a b) a)))  ; 3 (define, case-lambda, f)
(guard (e ((string? e) (f e))) (raise 'x))      ; 4 (guard, string?, f, raise)
"string ( ; \" (a)"
