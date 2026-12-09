/*
 * Usage texts of the I/O functions, as print_usage reports them in GNU Octave.
 */
typedef struct {
  const char *name;
  const char *usage;
} io_usage_ent;

static const io_usage_ent io_usage_tab[] = {
  {"startsWith", " -- RETVAL = startsWith (STR, PATTERN)\n -- RETVAL = startsWith (STR, PATTERN, \"IgnoreCase\", IGNORE_CASE)"},
  {"endsWith", " -- RETVAL = endsWith (STR, PATTERN)\n -- RETVAL = endsWith (STR, PATTERN, \"IgnoreCase\", IGNORE_CASE)"},
  {"regexptranslate", " -- STR = regexptranslate (OP, S)"},
  {"base64_encode", " -- S = base64_encode (X)"},
  {"base64_decode", " -- X = base64_decode (S)\n -- X = base64_decode (S, DIMS)"},
  {"dlmwrite", " -- dlmwrite (FILE, M)\n -- dlmwrite (FILE, M, DELIM, R, C)\n -- dlmwrite (FILE, M, KEY, VAL ...)\n -- dlmwrite (FILE, M, \"-append\", ...)\n -- dlmwrite (FID, ...)"},
  {"is_absolute_filename", " -- TF = is_absolute_filename (FILE)"},
  {"is_rooted_relative_filename", " -- TF = is_rooted_relative_filename (FILE)"},
  {"make_absolute_filename", " -- ABS_FNAME = make_absolute_filename (FILE)"},
  {"canonicalize_file_name", " -- [CNAME, STATUS, MSG] = canonicalize_file_name (FNAME)"},
  {"unsetenv", " -- unsetenv (\"VAR\")\n -- STATUS = unsetenv (\"VAR\")"},
  {"jsonencode", " -- JSON_TXT = jsonencode (OBJECT)\n -- JSON_TXT = jsonencode (..., \"ConvertInfAndNaN\", TF)\n -- JSON_TXT = jsonencode (..., \"PrettyPrint\", TF)"},
  {"jsondecode", " -- OBJECT = jsondecode (JSON_TXT)\n -- OBJECT = jsondecode (..., \"ReplacementStyle\", RS)\n -- OBJECT = jsondecode (..., \"Prefix\", PFX)\n -- OBJECT = jsondecode (..., \"makeValidName\", TF)"},
  {"rmdir", " -- rmdir DIR\n -- rmdir (DIR, \"s\")\n -- [STATUS, MSG, MSGID] = rmdir (...)"},
  {"textscan", " -- C = textscan (FID, FORMAT)\n -- C = textscan (FID, FORMAT, REPEAT)\n -- C = textscan (FID, FORMAT, PARAM, VALUE, ...)\n -- C = textscan (FID, FORMAT, REPEAT, PARAM, VALUE, ...)\n -- C = textscan (STR, ...)\n -- [C, POSITION, ERRMSG] = textscan (...)"},
  {"strread", " -- [A, ...] = strread (STR)\n -- [A, ...] = strread (STR, FORMAT)\n -- [A, ...] = strread (STR, FORMAT, FORMAT_REPEAT)\n -- [A, ...] = strread (STR, FORMAT, PROP1, VALUE1, ...)\n -- [A, ...] = strread (STR, FORMAT, FORMAT_REPEAT, PROP1, VALUE1, ...)"},
  {"setpref", " -- setpref (\"GROUP\", \"PREF\", VAL)\n -- setpref (\"GROUP\", {\"PREF1\", \"PREF2\", ...}, {VAL1, VAL2, ...})"},
  {"ispref", " -- TF = ispref (\"GROUP\", \"PREF\")\n -- TF = ispref (\"GROUP\", {\"PREF1\", \"PREF2\", ...})\n -- TF = ispref (\"GROUP\")"},
  {"addpref", " -- addpref (\"GROUP\", \"PREF\", VAL)\n -- addpref (\"GROUP\", {\"PREF1\", \"PREF2\", ...}, {VAL1, VAL2, ...})"},
  {"rmpref", " -- rmpref (\"GROUP\", \"PREF\")\n -- rmpref (\"GROUP\", {\"PREF1\", \"PREF2\", ...})\n -- rmpref (\"GROUP\")"},
  {"unzip", " -- unzip (ZIPFILE)\n -- unzip (ZIPFILE, DIR)\n -- FILELIST = unzip (...)"},
  {"zip", " -- FILELIST = zip (ZIPFILE, FILES)\n -- FILELIST = zip (ZIPFILE, FILES, ROOTDIR)"},
  {"gzip", " -- FILELIST = gzip (FILES)\n -- FILELIST = gzip (FILES, DIR)"},
  {"gunzip", " -- gunzip (GZFILE)\n -- gunzip (GZFILE, OUTDIR)\n -- FILELIST = gunzip (...)"},
  {"tar", " -- FILELIST = tar (TARFILE, FILES)\n -- FILELIST = tar (TARFILE, FILES, ROOTDIR)"},
  {"untar", " -- untar (TARFILE)\n -- untar (TARFILE, DIR)\n -- FILELIST = untar (...)"},
  {"imread", " -- [IMG, MAP, ALPHA] = imread (FILENAME)\n -- [...] = imread (URL)\n -- [...] = imread (..., EXT)\n -- [...] = imread (..., IDX)\n -- [...] = imread (..., PARAM1, VALUE1, ...)"},
  {"imwrite", " -- imwrite (IMG, FILENAME)\n -- imwrite (IMG, FILENAME, EXT)\n -- imwrite (IMG, MAP, FILENAME)\n -- imwrite (..., PARAM1, VAL1, ...)"},
  {"imfinfo", " -- INFO = imfinfo (FILENAME)\n -- INFO = imfinfo (URL)\n -- INFO = imfinfo (..., EXT)"},
  {"ind2rgb", " -- RGB = ind2rgb (X, MAP)\n -- [R, G, B] = ind2rgb (X, MAP)"},
  {"rgb2gray", " -- I = rgb2gray (RGB_IMG)\n -- GRAY_MAP = rgb2gray (RGB_MAP)"},
  {"fseek", " -- STATUS = fseek (FID, OFFSET)\n -- STATUS = fseek (FID, OFFSET, ORIGIN)"},
  {"ftell", " -- POS = ftell (FID)"},
  {"frewind", " -- frewind (FID)\n -- STATUS = frewind (FID)"},
  {"fread", " -- VAL = fread (FID)\n -- VAL = fread (FID, SIZE)\n -- VAL = fread (FID, SIZE, PRECISION)\n -- VAL = fread (FID, SIZE, PRECISION, SKIP)\n -- VAL = fread (FID, SIZE, PRECISION, SKIP, ARCH)\n -- [VAL, COUNT] = fread (...)"},
  {"fwrite", " -- COUNT = fwrite (FID, DATA)\n -- COUNT = fwrite (FID, DATA, PRECISION)\n -- COUNT = fwrite (FID, DATA, PRECISION, SKIP)\n -- COUNT = fwrite (FID, DATA, PRECISION, SKIP, ARCH)"},
  {"fopen", " -- FID = fopen (NAME)\n -- FID = fopen (NAME, MODE)\n -- FID = fopen (NAME, MODE, ARCH)\n -- FID = fopen (NAME, MODE, ARCH, ENCODING)\n -- [FID, MSG] = fopen (...)\n -- FID_LIST = fopen (\"all\")\n -- [FILE, MODE, ARCH, ENCODING] = fopen (FID)"},
  {"fclose", " -- STATUS = fclose (FID)\n -- STATUS = fclose (\"all\")"},
  {"csvwrite", " -- csvwrite (FILENAME, X)\n -- csvwrite (FILENAME, X, DLM_OPTS)"},
  {NULL, NULL}};

static void io_usage_error(const char *name) {
  int i;
  for (i = 0; io_usage_tab[i].name; i++)
    if (!strcmp(io_usage_tab[i].name, name))
      oc_error_id("Octave:invalid-fun-call", "Invalid call to %s.  Correct usage is:\n\n%s", name, io_usage_tab[i].usage);
  oc_error_id("Octave:invalid-fun-call", "Invalid call to %s", name);
}

static void io_nargchk(const char *fname, int nin, int lo, int hi) {
  if (nin < lo || (hi >= 0 && nin > hi)) io_usage_error(fname);
}
