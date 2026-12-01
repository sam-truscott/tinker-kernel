package uk.co.wumpus.tinker.builder.apps;

import java.io.ByteArrayInputStream;
import java.io.File;
import java.util.Arrays;
import java.util.concurrent.atomic.AtomicInteger;

import org.junit.After;
import org.junit.Assert;
import org.junit.Before;
import org.junit.Test;
import org.mockito.ArgumentMatchers;
import org.mockito.MockedConstruction;
import org.mockito.Mockito;

public class ElfTest {

	private final AtomicInteger returnCode = new AtomicInteger(0);
	private MockedConstruction<ProcessBuilder> builders;

	@Before
	public void setup() {
		this.builders = Mockito.mockConstruction(ProcessBuilder.class, (builder, context) -> {
			final Process proc = Mockito.mock(Process.class);
			Mockito.when(proc.waitFor()).thenAnswer(i -> Integer.valueOf(this.returnCode.get()));
			Mockito.when(proc.getInputStream()).thenReturn(new ByteArrayInputStream(new byte[0]));
			Mockito.when(proc.getErrorStream()).thenReturn(new ByteArrayInputStream(new byte[0]));
			Mockito.when(builder.start()).thenReturn(proc);
		});
	}

	@After
	public void tearDown() {
		this.builders.close();
	}

	@SuppressWarnings({ "null", "static-method" })
	@Test
	public void test() throws Exception {
		final File f = File.createTempFile("tmp-file-", ".tmp");
		f.deleteOnExit();
		try {
			Elf b = new Elf(f, "myarch");
			Assert.assertTrue(Arrays.equals(new byte[]{}, b.getData()));
			Assert.assertEquals(f, b.getFile());
			b.validate();
			Payload p = Mockito.mock(Payload.class);
			b.copyTo(p);
			Mockito.verify(p, Mockito.times(1)).write(ArgumentMatchers.eq(new byte[]{}));
		} finally {
			f.delete();
		}
	}

	@Test(expected=ApplicationException.class)
	public void testValidationFailure() throws Exception {
		final File f = File.createTempFile("tmp-file-", ".tmp");
		f.deleteOnExit();
		try {
			Elf b = new Elf(f, "myarch");
			this.returnCode.set(1);
			b.validate();
		} finally {
			f.delete();
		}
	}
}
