# differ.py record played - says where a level first runs differently from its
# record, and in how many ticks. Only the first one tells the cause: whatever
# comes after it may be a consequence.
import sys

def ticks(filename):
    changes = {}
    for line in open(filename):
        tick, _, rest = line.rstrip('\n').partition(': ')
        changes[tick] = set(rest.split('; '))
    return changes

record, played = ticks(sys.argv[1]), ticks(sys.argv[2])
wrong = [t for t in sorted(set(record) | set(played), key=lambda t: (not t.isdigit(), t.zfill(9)))
         if record.get(t) != played.get(t)]
first = wrong[0]
only = lambda a, b: '; '.join(sorted(a.get(first, set()) - b.get(first, set()))) or 'nothing more'
print('%d of its ticks differ, the first is %s\n      1.1.2: %s\n      now:   %s' %
      (len(wrong), first, only(record, played), only(played, record)))
