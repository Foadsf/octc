% Ranges written directly as subscripts, which octc does not store in full, and the
% position Octave names when a subscript is out of range (the largest one).
1;
function report (f)
  try
    f ();
  catch e
    disp (e.message);
  end
end
function r = pick (f, varargin)
  r = f(1:3, varargin{:});
end

x = 1:12;
A = reshape (1:12, 3, 4);
c = num2cell (x);
s = struct ('v', c);
z = x + 1i * (12:-1:1);
t = 'the quick brown fox';
B = reshape (1:24, 2, 3, 4);

disp (x(3:7)); disp (x(1:3:12)); disp (x(12:-4:1)); disp (x(end-2:end)); disp (x(end:-1:end-3));
disp (x.'(2:4)); disp (A(2:7)); disp (A(2:3, 1:2)); disp (A(3:-1:1, [1 end])); disp (A(:, 2:3)); disp (A(2:3, :));
disp (t(5:9)); disp (t(end:-1:1)); disp (class (single (x)(2:3))); disp (int8 (x)(4:6)); disp (z(2:4)); disp (z(1:2:5));
disp (cell2mat (c(2:5))); disp (size (s(2:4))); disp (s(3:4)(2).v); disp (B(1:2, 2:3, 3:4)); disp (B(1:2, 5).');
disp (size (x(4:3))); disp (size (A(4:3))); disp (size (A(1:0, :))); disp (size (A(1:0, 1:2))); disp (x(3:3)); disp (size (A(1:2)));
disp (sparse (A)(1:2, 2:3)); disp (full (sparse (A)(2:3, 1).'));
f = @(k) numel (k); disp (f(1:9)); disp (pick (@(a, b) sum (a) * b, 2)); disp (pick (@numel));
k = 2; n = 5; disp (x(k:n)); disp (x(k:k:n)); disp (x(int8 (2):4)); disp (x(single (2):4)); disp ('a':'e'); disp (A(x(1:2), x(2:3)));
y = x; y(2:4) = []; disp (y); y(1:2) = 0; disp (y); y(end+1:end+3) = 7; disp (y);

report (@() x(5:20)); report (@() x(20:-5:1)); report (@() x([12 15 13])); report (@() x(-1:3)); report (@() x(0:3));
report (@() x(5:-1:-2)); report (@() x([3 0 15])); report (@() x([1 15 2.5])); report (@() A(2:5, 1)); report (@() A(1, [6 9 5]));
report (@() A(2:7, 8:9)); report (@() A([5 4; 9 14])); report (@() A(3:20)); report (@() A(1:2, 1:2, 2:3));
report (@() x(logical ([zeros(1, 12) 1 1 0]))); report (@() c(2:15)); report (@() x(true:3));

% fread in one go, limited, in steps, and the search that reads the result
fn = tempname ();
u = repmat ("<a b='1'>\n", 1, 2000);
fid = fopen (fn, 'w'); fwrite (fid, u); fclose (fid);
fid = fopen (fn, 'r');
h = fread (fid, 7, '*char').'; r = fread (fid, Inf, '*char').'; e = fread (fid, Inf);
fclose (fid);
disp ([h r](1:12)); disp (isequal ([h r], u)); disp (size (e));
fid = fopen (fn, 'r'); m = fread (fid, [10 Inf], 'uint8=>char'); fseek (fid, 5, 'bof'); w = fread (fid, 6000); g = ftell (fid); fclose (fid);
disp (size (m)); disp (isequal (m(:).', u)); disp (isequal (char (w.'), u(6:6005))); disp (g);
delete (fn);
p = strfind (u, 'b='); disp ([numel(p) p(1:3) p(end)]); disp (strfind ('aaaa', 'aa')); disp (strfind ('aaaa', 'aa', 'overlaps', false));
disp (size (strfind ('abc', 'd'))); disp (size (strfind ('', 'd'))); disp (strfind ('abcab', 'ab')); disp (strfind ('abc', 'c'));
% complex columns, N-D arrays and character ranges as disp and display print them
z = [2 3 4] + 1i * [11 10 9], disp (z); [1.5+12i 3+1i], w = -0.5 + 10i, disp (reshape (1:8, 2, 2, 2)); disp (reshape (1:3, 1, 1, 3)); r = 'a':3:'z'
