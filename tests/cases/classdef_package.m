% classdef in packages: qualified superclass, abstract methods, static calls through the package path
addpath(fullfile(fileparts(mfilename('fullpath')), 'cdef_pkg'));
c = geo.shapes.Circle(2);
r = geo.shapes.Rect(3, 4);
disp(class(c))
disp(c.summary())
disp(r.summary())
shapes = {c, r, geo.shapes.Circle.unit()};
total = 0;
for k = 1:numel(shapes)
  total = total + shapes{k}.area();
end
printf('%.4f\n', total);
disp(isa(c, 'geo.Shape'))
disp(isa(c, 'handle'))
disp(isa(r, 'geo.shapes.Circle'))
disp(c.KIND)
disp(geo.shapes.Circle.KIND)
disp(geo.util.twice(21))
try
  s = geo.Shape('x');
catch err
  disp(err.message)
end
c.radius = 5;
q = c;
q.radius = 6;
disp(c.radius)
disp(ismethod(c, 'area'))
c
