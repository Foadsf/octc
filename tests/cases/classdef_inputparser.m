p = inputParser;
p.FunctionName = 'myfun';
p.addRequired('a', @isnumeric);
p.addOptional('b', 5, @isnumeric);
p.addParameter('mode', 'fast', @ischar);
p.addParameter('Tol', 1e-3);
p.addSwitch('verbose');
p.parse(1, 'mode', 'slow');
disp(p.Results)
disp(p.UsingDefaults)
r = p.Results;
printf('%d %d %s %g %d\n', r.a, r.b, r.mode, r.Tol, r.verbose);
p
disp(class(p))
disp(isa(p, 'handle'))
try, p.parse('x'); catch e, disp(e.message), end
try, p.parse(1, 2, 'mode', 3); catch e, disp(e.message), end
try, p.parse(1, 'bogus', 3); catch e, disp(e.message), end
try, p.parse(1, 'mode'); catch e, disp(e.message), end
p.KeepUnmatched = true;
p.parse(1, 2, 'bogus', 3, 'verbose');
disp(p.Unmatched)
disp(p.Results.verbose)
disp(p.Parameters)
p.parse(1, 7, 'TOL', 5, 'mo', 'x');
disp(p.Results.b)
disp(p.Results.Tol)
disp(p.Results.mode)
q = inputParser;
q.addParameter('x', 1);
q.addParameter('y', {1, 2});
q.parse(struct('x', 5));
disp(q.Results.x)
disp(iscell(q.Results.y))
disp(q.UsingDefaults)
q.parse('y', 3, 'x', 4);
disp([q.Results.x q.Results.y])
z = inputParser;
z.addRequired('n');
z.addOptional('s', 'abc');
z.parse(10);
disp(z.Results.s)
z.parse(10, 'xyz');
disp(z.Results.s)
try, z.addRequired('late'); catch e, disp(e.message), end
try, z.addOptional('n', 1); catch e, disp(e.message), end
try, z.parse(); catch e, disp(e.message), end
