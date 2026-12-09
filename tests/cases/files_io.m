% file system, delimited I/O, evalc and onCleanup
1;

function r = cleanup_demo ()
  c = onCleanup (@() disp ("cleanup ran"));
  disp ("in body");
  r = 7;
end

function noisy (n)
  for k = 1:n
    printf ("line %d\n", k);
  end
  x = n * 2
end

[d, n, e] = fileparts (fullfile ("a", "b", "c.txt"));
printf ("[%s] [%s] [%s]\n", strrep (d, filesep, "/"), n, e);
[d, n, e] = fileparts ("noext");
printf ("[%s] [%s] [%s]\n", d, n, e);
disp (mfilename ());

f = [tempname() ".csv"];
fid = fopen (f, "w");
fprintf (fid, "x,y,z\n1,2,3\n4,,6\n7,8\n");
fclose (fid);
disp (dlmread (f, ",", 1, 0));
disp (csvread (f, 1, 1));
disp (dlmread (f, ",", [1 0 2 1]));
disp (dlmread (f, ",", 1, 0, "emptyvalue", -1));
delete (f);
printf ("exists after delete: %d\n", exist (f, "file"));

g = [tempname() ".txt"];
fid = fopen (g, "w");
fprintf (fid, "1 2.5 -3\n4e2\t5 6\n");
fclose (fid);
disp (dlmread (g));
delete (g);

s = evalc ("noisy (3)");
printf ("captured %d chars\n", numel (s));
printf ("<%s>\n", strtrim (s));
s = evalc ("error ('boom')", "disp ('caught')");
printf ("<%s>\n", strtrim (s));
try
  s = evalc ("disp (1); error ('octc:test', 'inner failure')");
catch err
  printf ("rethrown: %s\n", err.message);
end
disp ("after evalc");

r = cleanup_demo ();
printf ("r = %d\n", r);
c = onCleanup (@() disp ("scope cleanup"));
clear c
disp ("done");
