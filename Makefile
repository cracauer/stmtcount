CXX ?= c++
CXXFLAGS ?= -std=c++17 -O2 -Wall -Wextra
INSTALL ?= install
PREFIX ?= /usr/local
BINDIR ?= $(PREFIX)/bin
MANDIR ?= $(PREFIX)/share/man

stmtcount: stmtcount.cpp
	$(CXX) $(CXXFLAGS) -o $@ stmtcount.cpp

test: stmtcount
	./stmtcount tests

install: stmtcount
	$(INSTALL) -d $(DESTDIR)$(BINDIR) $(DESTDIR)$(MANDIR)/man1
	$(INSTALL) -m 755 stmtcount $(DESTDIR)$(BINDIR)/stmtcount
	$(INSTALL) -m 644 stmtcount.1 $(DESTDIR)$(MANDIR)/man1/stmtcount.1

uninstall:
	rm -f $(DESTDIR)$(BINDIR)/stmtcount $(DESTDIR)$(MANDIR)/man1/stmtcount.1

clean:
	rm -f stmtcount

.PHONY: test install uninstall clean
