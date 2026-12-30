/* The installer parts visitors can choose from. Downloads stay switched off while any plugin is
   missing. Add each one once it is built and tested on a Mac, with its file in downloads/ and its
   size in MB:
     'Half Speed': { file: 'HalfSpeed-0.1.0.pkg', mb: 2.1 },
   The name must match demos.js. build.py reads the file names and checks that they are there. */
const DOWNLOADS = {};
