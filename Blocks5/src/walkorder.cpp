#include "pch.h"
#include "walkorder.h"
#include "object.h"

// The std::sort of Visual C++ 2013, which 1.1.2 was built with, for the walk
// order alone. Up to 32 objects it is an insertion sort, which leaves objects
// of the same rank as they were. A longer list is first split round a guess at
// its median, and that is where objects of the same rank can change places:
// the comparisons and swaps below have to stay as they are, in this sequence.
//
// The library switches to a heap sort when a list keeps splitting badly. That
// part is missing here because nothing a level holds comes near it.
namespace
{
	const ptrdiff_t MAX_INSERTION_SORT = 32;
	const ptrdiff_t MAX_MEDIAN_OF_THREE = 40;

	bool comesBefore(const Object* p_a,
					 const Object* p_b)
	{
		if(p_a->getDepth() > p_b->getDepth()) return true;
		if(p_a->getDepth() < p_b->getDepth()) return false;

		// In double, down to the last bit of what the easing left over: that
		// says which of two objects in a row comes first (Object::shownPosition).
		const double y1 = p_a->getRealShownPosition().y;
		const double y2 = p_b->getRealShownPosition().y;
		if(y1 < y2) return true;
		if(y1 > y2) return false;

		return p_a->getBatchNumber() < p_b->getBatchNumber();
	}

	bool ranksTheSame(const Object* p_a,
					  const Object* p_b)
	{
		return !comesBefore(p_a, p_b) && !comesBefore(p_b, p_a);
	}

	void sortThree(Object** pp_a,
				   Object** pp_b,
				   Object** pp_c)
	{
		if(comesBefore(*pp_b, *pp_a)) std::swap(*pp_b, *pp_a);
		if(comesBefore(*pp_c, *pp_b))
		{
			std::swap(*pp_c, *pp_b);
			if(comesBefore(*pp_b, *pp_a)) std::swap(*pp_b, *pp_a);
		}
	}

	// Splits a list in three round a guess at its median and returns the middle
	// part, the objects that rank the same as the guess.
	std::pair<Object**, Object**> split(Object** pp_first,
										Object** pp_end)
	{
		Object** pp_middle = pp_first + (pp_end - pp_first) / 2;
		Object** pp_last = pp_end - 1;
		if(pp_last - pp_first > MAX_MEDIAN_OF_THREE)
		{
			// the median of three medians of three
			const ptrdiff_t step = (pp_last - pp_first + 1) / 8;
			sortThree(pp_first, pp_first + step, pp_first + 2 * step);
			sortThree(pp_middle - step, pp_middle, pp_middle + step);
			sortThree(pp_last - 2 * step, pp_last - step, pp_last);
			sortThree(pp_first + step, pp_middle, pp_last - step);
		}
		else sortThree(pp_first, pp_middle, pp_last);

		// The middle part, which grows from here in both directions.
		Object** pp_from = pp_middle;
		Object** pp_to = pp_middle + 1;
		while(pp_from > pp_first && ranksTheSame(*(pp_from - 1), *pp_from)) --pp_from;
		while(pp_to < pp_end && ranksTheSame(*pp_to, *pp_from)) ++pp_to;

		// Everything in [pp_left, pp_right) is where it belongs.
		Object** pp_left = pp_from;
		Object** pp_right = pp_to;
		for(;;)
		{
			// Go on to the right until something belongs on the left ...
			for(; pp_right < pp_end; ++pp_right)
			{
				if(comesBefore(*pp_from, *pp_right)) continue;
				if(comesBefore(*pp_right, *pp_from)) break;
				std::swap(*pp_to++, *pp_right);
			}

			// ... and to the left until something belongs on the right.
			for(; pp_left > pp_first; --pp_left)
			{
				if(comesBefore(*(pp_left - 1), *pp_from)) continue;
				if(comesBefore(*pp_from, *(pp_left - 1))) break;
				std::swap(*--pp_from, *(pp_left - 1));
			}

			if(pp_left == pp_first && pp_right == pp_end) return std::make_pair(pp_from, pp_to);

			if(pp_left == pp_first)
			{
				// The left side is done: move the middle part up by one.
				if(pp_to != pp_right) std::swap(*pp_from, *pp_to);
				++pp_to;
				std::swap(*pp_from++, *pp_right++);
			}
			else if(pp_right == pp_end)
			{
				// The right side is done: move the middle part down by one.
				std::swap(*--pp_left, *--pp_from);
				std::swap(*pp_from, *--pp_to);
			}
			else std::swap(*pp_right++, *--pp_left);
		}
	}

	void sortRange(Object** pp_first,
				   Object** pp_end)
	{
		// The shorter side recurses, so the stack stays shallow.
		while(pp_end - pp_first > MAX_INSERTION_SORT)
		{
			const std::pair<Object**, Object**> middle = split(pp_first, pp_end);
			if(middle.first - pp_first < pp_end - middle.second)
			{
				sortRange(pp_first, middle.first);
				pp_first = middle.second;
			}
			else
			{
				sortRange(middle.second, pp_end);
				pp_end = middle.first;
			}
		}

		for(Object** pp_next = pp_first; pp_next < pp_end; ++pp_next)
		{
			Object* const p_object = *pp_next;
			Object** pp_gap = pp_next;
			for(; pp_gap > pp_first && comesBefore(p_object, *(pp_gap - 1)); --pp_gap) *pp_gap = *(pp_gap - 1);
			*pp_gap = p_object;
		}
	}
}

void sortIntoWalkOrder(std::vector<Object*>& objects)
{
	if(objects.empty()) return;

	Object** const pp_first = &objects[0];
	sortRange(pp_first, pp_first + objects.size());
}
