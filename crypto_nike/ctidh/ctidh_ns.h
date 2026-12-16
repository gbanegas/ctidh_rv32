#ifndef CTIDH_NS_H
#define CTIDH_NS_H

/*
 * Symbol namespacing, as in high-ctidh's Makefile
 * (-D'NAMESPACEBITS(x)=highctidh_511_##x' ...), but derived from -DBITS
 * so the build system only has to pass -DBITS=511 or -DBITS=512.
 */

#ifndef BITS
#error "define BITS (511 or 512)"
#endif

#define CTIDH_NS_CAT3(a,b,c) a##b##_##c
#define CTIDH_NS_XCAT3(a,b,c) CTIDH_NS_CAT3(a,b,c)

#ifndef NAMESPACEBITS
#define NAMESPACEBITS(x) CTIDH_NS_XCAT3(highctidh_,BITS,x)
#endif
#ifndef NAMESPACEGENERIC
#define NAMESPACEGENERIC(x) highctidh_##x
#endif

#endif
