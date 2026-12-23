#ifndef _WALKORDER_H
#define _WALKORDER_H

class Object;

/*** The order a tick walks the objects in and a frame paints them in ***/

// This is one of the game's rules and not only a matter of looks: of two
// objects that want the same cell the first one walked gets it, and a bomb set
// off by its neighbour counts down a tick sooner or later depending on which
// of the two comes first. Levels, and the machines built in them, are timed to
// the tick, so the order is exactly the one of version 1.1.2, which they were
// built with. Simplifying it changes how some of them run.
//
// The deepest objects come first, then the upper rows, then the smaller batch
// number (Object::getBatchNumber). Two objects can still rank the same, and
// then the sorting algorithm decides which goes first. That is why it is
// written out in walkorder.cpp: std::sort settles it differently in every
// compiler's library.
//
// Sorting a sorted list changes nothing, so the number of frames painted
// between two ticks makes no difference to the next one.
void sortIntoWalkOrder(std::vector<Object*>& objects);

#endif
