% property get/set methods on a value class, Dependent properties, validation in setters
addpath(fullfile(fileparts(mfilename('fullpath')), 'cdef_access'));
t = Temp(100);
disp(t.fahrenheit)
disp(t.kelvin)
t.fahrenheit = 32;
disp(t.celsius)
u = t;
u.celsius = 50;
disp([t.celsius u.celsius])
try
  t.celsius = -300;
catch err
  disp(err.identifier)
  disp(err.message)
end
disp(t.celsius)
t.celsius = [1 2 3];
t.celsius(2) = 7;
disp(t.celsius)
try
  t.celsius(3) = -500;
catch err
  disp(err.message)
end
disp(t.celsius)
try
  v = Temp(-400);
catch err
  disp(err.message)
end
t
disp(Temp.ABS_ZERO)
w = Temp(25);
w.celsius += 5;
disp(w.celsius)
disp(w.fahrenheit)
