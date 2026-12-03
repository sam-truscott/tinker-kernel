package uk.co.wumpus.tinker.builder.apps;

import java.io.File;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.nio.file.Files;

import org.junit.Assert;
import org.junit.Test;
import org.mockito.ArgumentMatchers;
import org.mockito.Mockito;

import uk.co.wumpus.tinker.builder.util.Endian;

@SuppressWarnings("static-method")
public class PayloadTest {

	private static File tempFile(final byte[] content) throws Exception {
		final File f = File.createTempFile("payload-test-", ".tmp");
		f.deleteOnExit();
		Files.write(f.toPath(), content);
		return f;
	}

	private static byte[] filled(final int length, final int value) {
		final byte[] b = new byte[length];
		java.util.Arrays.fill(b, (byte) value);
		return b;
	}

	@Test
	public void testMockedApplications() throws Exception {
		final Application kernel = Mockito.mock(Application.class);
		final File image = File.createTempFile("temp-image-", ".tmp");
		image.deleteOnExit();
		try (Payload pl = new Payload(Endian.SMALL, image, kernel)) {
			final Application app1 = Mockito.mock(Application.class);
			final Application app2 = Mockito.mock(Application.class);
			pl.addApplication(app1);
			pl.addApplication(app2);
			Assert.assertEquals(0, pl.length());
			pl.write(new byte[]{1});
			Assert.assertEquals(1, pl.length());

			pl.writeToDisk();
			Mockito.verify(kernel).copyTo(ArgumentMatchers.eq(pl));
			Mockito.verify(app1).validate();
			Mockito.verify(app1).copyTo(ArgumentMatchers.eq(pl));
			Mockito.verify(app2).copyTo(ArgumentMatchers.eq(pl));
			Assert.assertEquals(Payload.PAGE_SIZE, pl.length());
		} finally {
			image.delete();
		}
	}

	@Test
	public void testLayout() throws Exception {
		final File kernelFile = tempFile(filled(4097 + 2, 0x11));
		final File app1File = tempFile(filled(5000, 0x22));
		final File app2File = tempFile(filled(10, 0x33));
		final File image = File.createTempFile("temp-image-", ".tmp");
		image.deleteOnExit();
		try (Payload pl = new Payload(Endian.SMALL, image, new Binary(kernelFile))) {
			pl.addApplication(new Binary(app1File));
			pl.addApplication(new Binary(app2File));
			pl.writeToDisk();
		}

		final ByteBuffer data = ByteBuffer.wrap(Files.readAllBytes(image.toPath())).order(ByteOrder.LITTLE_ENDIAN);
		final int tableStart = 4100; /* kernel padded to a word */
		final int entry = Payload.ENTRY_SIZE;
		Assert.assertEquals(0, data.get(4099));
		final int app1Start = 8192;
		final int app2Start = 16384; /* 8192 + 5000 rounded up to a page */
		Assert.assertEquals(app2Start + 10 - tableStart, data.getInt(tableStart));
		Assert.assertEquals(app1Start - tableStart, data.getInt(tableStart + 4));
		Assert.assertEquals(app2Start - tableStart, data.getInt(tableStart + 4 + entry));
		Assert.assertEquals(0, data.getInt(tableStart + 4 + (2 * entry)));
		Assert.assertEquals(truncated(app1File.getName()), name(data, tableStart + 8));
		Assert.assertEquals(truncated(app2File.getName()), name(data, tableStart + 8 + entry));
		Assert.assertEquals(0x22, data.get(app1Start));
		Assert.assertEquals(0x22, data.get(app1Start + 4999));
		Assert.assertEquals(0, data.get(app1Start + 5000));
		Assert.assertEquals(0x33, data.get(app2Start));
		Assert.assertEquals(app2Start + 10, data.capacity());
	}

	private static String truncated(final String name) {
		return name.substring(0, Math.min(name.length(), Payload.NAME_LENGTH - 1));
	}

	private static String name(final ByteBuffer data, final int offset) {
		final StringBuilder name = new StringBuilder();
		for (int i = 0; i < Payload.NAME_LENGTH && data.get(offset + i) != 0; i++) {
			name.append((char) data.get(offset + i));
		}
		return name.toString();
	}

	@Test
	public void testEntryNames() throws Exception {
		final Application unnamed = Mockito.mock(Application.class);
		final Application empty = Mockito.mock(Application.class);
		Mockito.when(empty.getName()).thenReturn("");
		final Application longName = Mockito.mock(Application.class);
		Mockito.when(longName.getName()).thenReturn("a".repeat(100));
		final Application named = Mockito.mock(Application.class);
		Mockito.when(named.getName()).thenReturn("elfWriteCodeTest");
		Assert.assertEquals(Payload.DEFAULT_NAME, new String(Payload.entryName(unnamed), 0, 3));
		Assert.assertEquals(Payload.NAME_LENGTH, Payload.entryName(unnamed).length);
		Assert.assertEquals(Payload.DEFAULT_NAME, new String(Payload.entryName(empty), 0, 3));
		final byte[] truncated = Payload.entryName(longName);
		Assert.assertEquals('a', truncated[Payload.NAME_LENGTH - 2]);
		Assert.assertEquals(0, truncated[Payload.NAME_LENGTH - 1]);
		Assert.assertEquals("elfWriteCodeTest", new String(Payload.entryName(named), 0, 16));
	}

	@Test
	public void testNoApplications() throws Exception {
		final File kernelFile = tempFile(filled(8, 0x11));
		final File image = File.createTempFile("temp-image-", ".tmp");
		image.deleteOnExit();
		try (Payload pl = new Payload(Endian.SMALL, image, new Binary(kernelFile))) {
			pl.writeToDisk();
		}
		final ByteBuffer data = ByteBuffer.wrap(Files.readAllBytes(image.toPath())).order(ByteOrder.LITTLE_ENDIAN);
		Assert.assertEquals(16, data.capacity());
		Assert.assertEquals(0, data.getInt(8));
		Assert.assertEquals(0, data.getInt(12));
	}
}
