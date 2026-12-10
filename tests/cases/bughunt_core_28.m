% C28: a value-class property setter that returns nothing is an error.
% (V28() constructs without assignment; the assignment is what must fail.)
addpath(fullfile(fileparts(mfilename('fullpath')), 'bughunt_core'));
o = V28();
assert(o.x == 0)
ok = false;
try
  o.x = 5;
catch
  ok = true;
end
assert(ok)
assert(o.x == 0)
disp('ok bughunt_core_28')
