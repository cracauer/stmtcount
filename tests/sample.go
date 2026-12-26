// Expected total: 41
package main // 1

import "os" // 1
import (    // entries only
	"fmt"    // 1
	m "math" // 1
)

/* block; comment */
type P struct { // 1 (fields do not count)
	x, y int
	f    func(int) error
}
type I interface{ Foo(); Bar() int } // 1
const (                              // entries only
	A = iota // 1
	B        // 1
)

var s = `raw; {
not code; }` // 1

func (p *P) Get(a [3]int) (n int, err error) { // 1
	x, c := 1, ';'       // 1
	if y := f(); y > 0 { // 1 (header parts do not count)
		return 1, nil // 1
	} else if x == 2 { // 1
	} else {
		x++ // 1
	}
outer:
	for i := 0; i < 3; i++ { // 1
		continue outer // 1
	}
	for _, v := range []P{{x: 1}, {x: 2}} { // 1
		_ = v // 1
	}
	for { // 1
		break // 1
	}
	switch z := any(x).(type) { // 1
	case int, []string:
		a(); b()    // 2
		fallthrough // 1
	default:
	}
	select { // 1
	case v := <-ch:
		use(v) // 1
	}
	defer func() { recover() }()                                         // 2
	go run(func(a int) map[string]int { return map[string]int{"a": 1} }) // 2
	t := struct{ a int }{1}                                              // 1
	var q, r = p.                                                        // 1
		x, 2
	{
		x = m[struct{}{}] // 1
	}
	if f := func() bool { return true }; f() { // 2
	}
	ch <- P{x: 1, // 1
		y: 2}
	return // 1
}

func ext(x int) int // 1

func gen[T any](x []T) []T { return x } // 2
